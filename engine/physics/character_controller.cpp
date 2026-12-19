#include "engine/physics/character_controller.hpp"
#include "engine/physics/continuous.hpp"

#include <algorithm>
#include <cmath>
#include <expected>
#include <stdexcept>
#include <utility>

namespace omg::physics {
namespace {
using V = glm::vec3;
using D = glm::dvec3;
using Status = CharacterStepStatus;
template <class T> using Trial = std::expected<T, Status>;
constexpr V vertical{0, 0, 1}; // only in the gravity-aligned LocalFrame
constexpr float tolerance = 2.e-6f;

bool valid(Stance value) { return value == Stance::standing || value == Stance::crouching; }
V horizontal(V v) { return {v.x, v.y, 0}; }
V tangent(V v, V normal) { return v - normal * glm::dot(v, normal); }
glm::mat3 basis(const CharacterPose &p) {
    return {p.forward, glm::cross(p.up, p.forward), p.up};
}

struct Contact {
    float fraction;
    V normal, point;
    bool edge;
};
using Hit = std::optional<Contact>;
struct Probe {
    Support support;
    V normal;
    V foot;
    float surface{};
};

// The whole trial, including rejected stair paths, reads one immutable lease.
struct Motor {
    const rigid::StaticView &scene;
    const CharacterConfig &cfg;
    rigid::LocalFrame frame;
    float limit;
    float height;

    D world(V p) const { return frame.origin + frame.offset(p); }
    float radius() const { return cfg.radius + cfg.skin; }
    rigid::Capsule capsule() const { return {radius(), height * .5f - cfg.radius}; }

    template <class F>
    bool visit(V foot, V delta, F &&inspect) const {
        const D a = world(foot + vertical * cfg.radius);
        const D b = world(foot + vertical * (height - cfg.radius));
        const D travel = frame.offset(delta);
        const D lo = glm::min(a, b) + glm::min(travel, D(0));
        const D hi = glm::max(a, b) + glm::max(travel, D(0));
        const float band = radius() + tolerance;
        if (scene.coverage({lo, hi, band}) == Coverage::pending)
            return false;

        auto local = [&](const rigid::WorldTriangle &t) {
            inspect(rigid::Facet{frame.point(t.a), frame.point(t.b), frame.point(t.c)});
        };
        scene.visit(lo - double(band), hi + double(band), &local,
                    [](void *ptr, const rigid::CookedChunk &, const rigid::WorldTriangle &t) {
                        (*static_cast<decltype(local) *>(ptr))(t);
                    });
        return true;
    }

    Trial<V> recover() const {
        V foot{};
        const rigid::Shape shape = capsule();
        float budget = cfg.maxRecovery;
        for (unsigned pass = 0; pass <= 6; ++pass) {
            float depth = tolerance;
            V correction{};
            auto resolve = [&](const rigid::Facet &f) {
                const auto patch = rigid::collideFacet(shape, foot + vertical * (.5f * height),
                                                       glm::mat3(1), f, 0);
                if (!patch)
                    return;
                for (unsigned i = 0; i < patch->count; ++i) {
                    const auto &p = patch->points[i];
                    const float d = glm::dot(p.a - p.b, patch->normal);
                    if (d > depth) {
                        correction = -patch->normal * d;
                        depth = d;
                    }
                }
            };
            if (!visit(foot, {}, resolve))
                return std::unexpected(Status::waitingForCoverage);
            if (depth == tolerance)
                return foot;
            if (depth > budget || pass == 6)
                return std::unexpected(Status::trapped);
            foot += correction;
            budget -= depth;
        }
        std::unreachable();
    }

    Trial<Hit> sweep(V foot, V delta) const {
        Hit best;
        bool exhausted = false;
        const rigid::Shape shape = capsule();
        const rigid::MovingShape mover{shape, foot + vertical * (.5f * height), glm::mat3(1), delta, {}};
        auto check = [&](const rigid::Facet &triangle) {
            const auto result = rigid::sweepLinear(mover, triangle, best ? best->fraction : 1.f);
            exhausted |= std::holds_alternative<rigid::SweepExhausted>(result);
            const auto *impact = std::get_if<rigid::Impact>(&result);
            if (!impact)
                return;
            const V n = -impact->normal;
            if (!best || impact->time < best->fraction ||
                (impact->time == best->fraction && n.z > best->normal.z)) {
                const V face = glm::normalize(glm::cross(triangle.b - triangle.a, triangle.c - triangle.a));
                best = Contact{impact->time, n, impact->b, std::abs(glm::dot(face, n)) < 1 - tolerance};
            }
        };
        if (!visit(foot, delta, check))
            return std::unexpected(Status::waitingForCoverage);
        if (exhausted)
            return std::unexpected(Status::sweepExhausted);
        return best;
    }

    Trial<Probe> ground(V start, float distance) const {
        const V down = -vertical * distance;
        const auto cast = sweep(start, down);
        if (!cast)
            return std::unexpected(cast.error());
        if (!*cast)
            return Probe{Support::airborne, {}, start};
        const auto &hit = **cast;
        const V foot = start + down * hit.fraction;
        if (hit.normal.z >= limit)
            return Probe{Support::grounded, hit.normal, foot, hit.point.z};

        // A hemisphere resting on the lip sees a steep radial normal. Require
        // a real tread just inside it, never infer one from a wall normal.
        const V inset = hit.point - horizontal(hit.normal) * .002f;
        const D origin = world(inset + vertical * .006f);
        const D axis = frame.axes[2];
        if (scene.coverage({origin, origin - .012 * axis, 0}) == Coverage::pending)
            return std::unexpected(Status::waitingForCoverage);
        const auto result = rigid::cast(scene, {origin, -axis, .012});
        if (std::holds_alternative<rigid::Pending>(result))
            return std::unexpected(Status::waitingForCoverage);
        if (const auto *top = std::get_if<rigid::Hit>(&result);
            top && std::abs(glm::dot(top->normal, axis)) >= limit &&
            frame.point(top->point).z - foot.z <= cfg.stepHeight + tolerance)
            return Probe{Support::grounded, hit.normal, foot, frame.point(top->point).z};
        return Probe{Support::tooSteep, hit.normal, foot};
    }

    struct Motion {
        V foot;
        bool obstacle{}, ceiling{};
    };
    Trial<Motion> slide(V foot, V remaining) const {
        Motion motion{foot};
        V first{};
        unsigned planes = 0;
        for (int i = 0; i < 6 && glm::length(remaining) > tolerance; ++i) {
            const auto cast = sweep(motion.foot, remaining);
            if (!cast)
                return std::unexpected(cast.error());
            if (!*cast) {
                motion.foot += remaining;
                break;
            }
            const auto &hit = **cast;
            motion.foot += hit.fraction * remaining;
            remaining *= 1 - hit.fraction;
            V n = hit.normal;
            motion.ceiling |= n.z < -tolerance;
            // A shallow riser's rounded lip can have a walkable contact
            // normal even when its actual tread exceeds the step budget.
            const bool highLip = hit.edge && hit.point.z - motion.foot.z > cfg.stepHeight + tolerance;
            const float lateral = glm::length(horizontal(n));
            if (lateral > tolerance && n.z >= -tolerance && (n.z < limit || highLip)) {
                motion.obstacle = true;
                const V side = horizontal(n) / lateral;
                // A steep contact must not turn a horizontal drive into lift.
                if (remaining.z >= 0)
                    n = side;
                else if (n.z > tolerance && glm::dot(horizontal(remaining), n) < 0)
                    remaining = tangent(remaining, side);
            }
            if (glm::dot(remaining, n) >= 0)
                continue;
            if (planes == 0) {
                first = n;
                planes = 1;
                remaining = tangent(remaining, n);
            } else if (planes == 1) {
                const V edge = glm::cross(first, n);
                if (glm::length(edge) < tolerance) {
                    remaining = tangent(remaining, n);
                    continue;
                }
                const V crease = glm::normalize(edge);
                remaining = crease * glm::dot(remaining, crease);
                planes = 2;
            } else {
                break;
            }
        }
        return motion;
    }

    Trial<V> stair(V foot, V drive, V baseline) const {
        V lift = vertical * cfg.stepHeight;
        const auto up = sweep(foot, lift);
        if (!up)
            return std::unexpected(up.error());
        if (*up)
            lift *= (**up).fraction;
        const auto forward = sweep(foot + lift, drive);
        if (!forward)
            return std::unexpected(forward.error());
        const V raised = foot + lift + drive * (*forward ? (**forward).fraction : 1.f);
        if (glm::dot(raised - baseline, drive) <= tolerance * glm::length(drive))
            return baseline;
        const auto landing = ground(raised, lift.z + cfg.skin);
        if (!landing)
            return std::unexpected(landing.error());
        if (landing->support != Support::grounded || landing->foot.z <= foot.z + tolerance ||
            landing->surface - foot.z > lift.z + tolerance)
            return baseline;
        return landing->foot;
    }
};

struct Update {
    CharacterPose pose;
    StanceChange change;
    V velocity;
    Support support;
};

Trial<Update> integrate(Motor &motor, CharacterPose pose, float oldSpeed, CharacterInput input,
                        float gravity) {
    const auto &cfg = motor.cfg;
    const auto recovered = motor.recover();
    if (!recovered)
        return std::unexpected(recovered.error());
    const V start = *recovered;
    auto change = StanceChange::unchanged;
    if (pose.stance != input.stance) {
        change = StanceChange::changed;
        if (input.stance == Stance::standing) {
            const auto rise = motor.sweep(start, vertical * (cfg.standingHeight - cfg.crouchingHeight));
            if (!rise)
                return std::unexpected(rise.error());
            if (*rise)
                change = StanceChange::blockedByCeiling;
        }
        if (change == StanceChange::changed) {
            pose.stance = input.stance;
            motor.height = pose.stance == Stance::standing ? cfg.standingHeight : cfg.crouchingHeight;
        }
    }

    const float dt = cfg.fixedDelta;
    const float probe = 2 * cfg.skin;
    const auto before = motor.ground(start, probe);
    if (!before)
        return std::unexpected(before.error());
    const bool attached = before->support == Support::grounded && oldSpeed <= 0;
    const bool jump = attached && input.jumpSpeed > 0;
    const bool walk = attached && !jump;
    const V drive = horizontal(V(glm::transpose(motor.frame.axes) * D(input.velocity)));
    V velocity = drive;
    if (walk) {
        const V n = before->normal;
        if (n.z >= motor.limit)
            velocity.z = -glm::dot(drive, n) / n.z;
    } else {
        velocity.z = (jump ? input.jumpSpeed : oldSpeed) - gravity * dt;
        if (before->support == Support::tooSteep && velocity.z <= 0) {
            const V n = before->normal;
            const V outward = glm::normalize(horizontal(n));
            velocity -= std::min(0.f, glm::dot(drive, outward)) * outward;
            velocity -= std::min(0.f, glm::dot(velocity, n)) * n;
        }
    }

    const auto motion = motor.slide(start, dt * velocity);
    if (!motion)
        return std::unexpected(motion.error());
    V end = motion->foot;
    if (walk && motion->obstacle && glm::length(drive) > 0) {
        const auto stepped = motor.stair(start, dt * drive, end);
        if (!stepped)
            return std::unexpected(stepped.error());
        end = *stepped;
    }

    Support support = Support::airborne;
    if (walk || velocity.z <= 0) {
        const auto after = motor.ground(end, walk ? cfg.stepDownHeight : probe);
        if (!after)
            return std::unexpected(after.error());
        if (after->support == Support::grounded) {
            support = Support::grounded;
            end = after->foot;
        } else if (after->support == Support::tooSteep && end.z - after->foot.z <= probe) {
            support = Support::tooSteep;
        }
    }
    V output = (end - start) / dt;
    if (support == Support::grounded || (motion->ceiling && output.z > 0) || walk)
        output.z = 0;
    pose.foot = motor.world(end);
    return Update{pose, change, V(motor.frame.offset(output)), support};
}
} // namespace

CharacterController::CharacterController(CharacterPose initial, CharacterConfig config)
    : config_(config), previous_(initial), current_(initial) {
    const auto &c = config_;
    for (float value : {c.radius, c.standingHeight, c.crouchingHeight, c.maxSlopeDegrees,
                        c.stepHeight, c.stepDownHeight, c.skin, c.maxRecovery, c.fixedDelta})
        if (!(value > 0 && std::isfinite(value)))
            throw std::invalid_argument("invalid character configuration");
    if (c.crouchingHeight <= 2 * c.radius || c.standingHeight <= c.crouchingHeight ||
        c.maxSlopeDegrees >= 90 || c.skin >= c.radius || c.skin <= tolerance)
        throw std::invalid_argument("invalid character dimensions or slope");
    slopeCos_ = std::cos(glm::radians(c.maxSlopeDegrees)) - tolerance;
    if (!valid(initial.stance) || !std::isfinite(glm::length(initial.foot)) ||
        !(std::abs(glm::length(initial.up) - 1) < 1.e-5f &&
          std::abs(glm::length(initial.forward) - 1) < 1.e-5f &&
          std::abs(glm::dot(initial.up, initial.forward)) < 1.e-5f))
        throw std::invalid_argument("invalid character pose");
}

CharacterResult CharacterController::step(const rigid::StaticView &view, const rigid::Gravity &field,
                                           CharacterInput input) {
    if (!valid(input.stance) || !std::isfinite(glm::length(input.velocity)) ||
        !std::isfinite(input.jumpSpeed) || input.jumpSpeed < 0 || !std::isfinite(input.yaw))
        throw std::invalid_argument("invalid character input");
    const V acceleration = field.at(current_.foot, velocity_);
    const float gravity = glm::length(acceleration);
    if (!(gravity > 0 && std::isfinite(gravity)))
        throw std::domain_error("character requires nonzero finite gravity");

    CharacterPose pose = current_;
    pose.up = -acceleration / gravity;
    const V axis = glm::cross(current_.up, pose.up);
    const float dot = glm::dot(current_.up, pose.up);
    const auto turn = dot < -1 + tolerance ? glm::quat(0.f, current_.forward)
                                          : glm::normalize(glm::quat(1 + dot, axis));
    const V forward = glm::angleAxis(input.yaw, pose.up) * (turn * current_.forward);
    pose.forward = glm::normalize(tangent(forward, pose.up));
    const D up = glm::normalize(D(pose.up));
    const D y = glm::normalize(glm::cross(up, D(pose.forward)));
    Motor motor{view, config_, {pose.foot, {glm::cross(y, up), y, up}}, slopeCos_,
                pose.stance == Stance::standing ? config_.standingHeight : config_.crouchingHeight};

    previous_ = current_;
    // A grounded tangent from the previous local frame is not takeoff
    // velocity, even when curvature makes its projection positive.
    const float oldSpeed = support_ == Support::grounded ? 0.f : glm::dot(velocity_, pose.up);
    const auto update = integrate(motor, pose, oldSpeed, input, gravity);
    if (!update)
        return {update.error(), StanceChange::unchanged};
    current_ = update->pose;
    support_ = update->support;
    velocity_ = update->velocity;
    return {Status::advanced, update->change};
}

CharacterPose CharacterController::sample(double alpha) const {
    if (!(alpha >= 0 && alpha <= 1))
        throw std::invalid_argument("invalid character interpolation fraction");
    if (alpha == 0)
        return previous_;
    if (alpha == 1 || (previous_.foot == current_.foot && previous_.up == current_.up &&
                       previous_.forward == current_.forward))
        return current_;
    const auto rotation = glm::normalize(glm::slerp(glm::quat_cast(basis(previous_)),
                                                     glm::quat_cast(basis(current_)), float(alpha)));
    return {previous_.foot + alpha * (current_.foot - previous_.foot),
            rotation * vertical, rotation * V(1, 0, 0), current_.stance};
}
} // namespace omg::physics
