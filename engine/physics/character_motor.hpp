#pragma once

#include "engine/physics/character_controller.hpp"
#include "engine/physics/continuous.hpp"

#include <algorithm>
#include <cmath>
#include <expected>
#include <functional>
#include <stdexcept>
#include <utility>

namespace omg::physics::character_detail {
using V = glm::vec3;
using D = glm::dvec3;
using Status = CharacterStepStatus;
template <class T> using Trial = std::expected<T, Status>;
constexpr V vertical{0, 0, 1}; // only in the gravity-aligned LocalFrame
constexpr float tolerance = 2.e-6f;

inline bool valid(Stance value) { return value == Stance::standing || value == Stance::crouching; }
inline V horizontal(V v) { return {v.x, v.y, 0}; }
inline V tangent(V v, V normal) { return v - normal * glm::dot(v, normal); }
inline glm::mat3 basis(const CharacterPose &p) {
    return {p.forward, glm::cross(p.up, p.forward), p.up};
}

struct TriangleSource {
    rigid::ChunkKey chunk;
    rigid::FeatureId feature;
    std::uint64_t revision;
};
struct BodySource {
    std::reference_wrapper<const rigid::State> state;
    float inverseMass;
};
struct DoorSource {};
struct Contact {
    float fraction;
    V normal, point;
    bool edge;
    std::variant<TriangleSource, BodySource, DoorSource> source;
};
using Hit = std::optional<Contact>;
struct Probe {
    Support support;
    V normal;
    V foot;
    float surface{};
    std::optional<Contact> contact{};
};

struct Interactions;
struct Motor;
Trial<Hit> obstacles(const Motor &, const Interactions &, const rigid::MovingShape &);
Status separate(const Motor &, const Interactions &, const rigid::MovingShape &, float &depth, V &correction);
[[nodiscard]] Status record(Interactions &, const Motor &, const Contact &, V velocity);

// The whole trial, including rejected stair paths, reads one immutable lease.
struct Motor {
    const rigid::StaticView &scene;
    const CharacterConfig &cfg;
    rigid::LocalFrame frame;
    float limit;
    float height;
    Interactions *interactions{};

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

        auto local = [&](const rigid::CookedChunk &chunk, const rigid::WorldTriangle &t) {
            inspect(chunk, t.feature, rigid::Facet{frame.point(t.a), frame.point(t.b), frame.point(t.c)});
        };
        scene.visit(lo - double(band), hi + double(band), &local,
                    [](void *ptr, const rigid::CookedChunk &chunk, const rigid::WorldTriangle &t) {
                        (*static_cast<decltype(local) *>(ptr))(chunk, t);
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
            auto resolve = [&](const rigid::CookedChunk &, rigid::FeatureId, const rigid::Facet &f) {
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
            if (interactions) {
                const rigid::MovingShape mover{shape, foot + vertical * (.5f * height), glm::mat3(1), {}, {}};
                const auto status = separate(*this, *interactions, mover, depth, correction);
                if (status != Status::advanced)
                    return std::unexpected(status);
            }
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
        auto check = [&](const rigid::CookedChunk &chunk, rigid::FeatureId id, const rigid::Facet &triangle) {
            const auto result = rigid::sweepLinear(mover, triangle, 1.f);
            exhausted |= std::holds_alternative<rigid::SweepExhausted>(result);
            const auto *impact = std::get_if<rigid::Impact>(&result);
            if (!impact)
                return;
            const V n = -impact->normal;
            const V face = glm::normalize(glm::cross(triangle.b - triangle.a, triangle.c - triangle.a));
            const bool edge = glm::length(glm::cross(face, n)) > tolerance;
            // At a shared diagonal both facets can report time zero. Prefer
            // the face over the rounded internal edge, even on vertical walls.
            if (!best || impact->time < best->fraction ||
                (impact->time == best->fraction &&
                 (best->edge != edge ? !edge : n.z > best->normal.z))) {
                best.emplace(Contact{impact->time, n, impact->b, edge,
                                     TriangleSource{chunk.key, id, chunk.geometryRevision}});
            }
        };
        if (!visit(foot, delta, check))
            return std::unexpected(Status::waitingForCoverage);
        if (exhausted)
            return std::unexpected(Status::sweepExhausted);
        if (interactions) {
            const auto other = obstacles(*this, *interactions, mover);
            if (!other)
                return std::unexpected(other.error());
            if (*other && (!best || (**other).fraction < best->fraction))
                return other;
        }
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
            return Probe{Support::grounded, hit.normal, foot, hit.point.z, hit};
        if (!std::holds_alternative<TriangleSource>(hit.source))
            return Probe{Support::tooSteep, hit.normal, foot};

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
            if (interactions) {
                const auto status = record(*interactions, *this, hit, remaining / cfg.fixedDelta);
                if (status != Status::advanced)
                    return std::unexpected(status);
            }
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

struct Start {
    CharacterPose pose;
    V position;
    StanceChange change;
    Probe ground;
};

Motor align(const rigid::StaticView &, const CharacterConfig &, float limit, CharacterPose &,
            V acceleration, float magnitude, float yaw);
Trial<Start> prepare(Motor &, CharacterPose, Stance);
Trial<Update> integrate(const Motor &, const Start &, float oldSpeed, V desired, float jumpSpeed,
                        float gravity, bool coyote = false);
} // namespace omg::physics::character_detail
