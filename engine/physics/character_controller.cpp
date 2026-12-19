#include "engine/physics/character_obstacles.hpp"

namespace omg::physics {
namespace character_detail {
Motor align(const rigid::StaticView &view, const CharacterConfig &config, float limit, CharacterPose &pose,
            V acceleration, float gravity, float yaw) {
    const CharacterPose initial = pose;
    pose.up = -acceleration / gravity;
    const V axis = glm::cross(initial.up, pose.up);
    const float dot = glm::dot(initial.up, pose.up);
    const auto turn = dot < -1 + tolerance ? glm::quat(0.f, initial.forward)
                                          : glm::normalize(glm::quat(1 + dot, axis));
    const V forward = glm::angleAxis(yaw, pose.up) * (turn * initial.forward);
    pose.forward = glm::normalize(tangent(forward, pose.up));
    const D up = glm::normalize(D(pose.up));
    const D y = glm::normalize(glm::cross(up, D(pose.forward)));
    return {view, config, {pose.foot, {glm::cross(y, up), y, up}}, limit,
                pose.stance == Stance::standing ? config.standingHeight : config.crouchingHeight};
}

Trial<Start> prepare(Motor &motor, CharacterPose pose, Stance target) {
    const auto &cfg = motor.cfg;
    const auto recovered = motor.recover();
    if (!recovered)
        return std::unexpected(recovered.error());
    const V start = *recovered;
    auto change = StanceChange::unchanged;
    if (pose.stance != target) {
        change = StanceChange::changed;
        if (target == Stance::standing) {
            const auto rise = motor.sweep(start, vertical * (cfg.standingHeight - cfg.crouchingHeight));
            if (!rise)
                return std::unexpected(rise.error());
            if (*rise)
                change = StanceChange::blockedByCeiling;
        }
        if (change == StanceChange::changed) {
            pose.stance = target;
            motor.height = pose.stance == Stance::standing ? cfg.standingHeight : cfg.crouchingHeight;
        }
    }

    const float probe = 2 * cfg.skin;
    const auto before = motor.ground(start, probe);
    if (!before)
        return std::unexpected(before.error());
    return Start{pose, start, change, *before};
}

Trial<Update> integrate(const Motor &motor, const Start &initial, float oldSpeed, V desired, float jumpSpeed,
                        float gravity, bool coyote) {
    auto [pose, start, change, before] = initial;
    const auto &cfg = motor.cfg;
    const float dt = cfg.fixedDelta, probe = 2 * cfg.skin;
    const bool attached = before.support == Support::grounded && oldSpeed <= 0;
    const bool jump = (attached || coyote) && jumpSpeed > 0;
    const bool walk = attached && !jump;
    const V drive = horizontal(V(glm::transpose(motor.frame.axes) * D(desired)));
    V velocity = drive;
    if (walk) {
        const V n = before.normal;
        if (n.z >= motor.limit)
            velocity.z = -glm::dot(drive, n) / n.z;
    } else {
        velocity.z = (jump ? jumpSpeed : oldSpeed) - gravity * dt;
        if (before.support == Support::tooSteep && velocity.z <= 0) {
            const V n = before.normal;
            const V outward = glm::normalize(horizontal(n));
            velocity -= std::min(0.f, glm::dot(drive, outward)) * outward;
            velocity -= std::min(0.f, glm::dot(velocity, n)) * n;
        }
    }

    const auto prior = motor.interactions ? motor.interactions->obstruction : Obstruction::clear;
    const auto priorCount = motor.interactions ? motor.interactions->count : 0;
    const auto motion = motor.slide(start, dt * velocity);
    if (!motion)
        return std::unexpected(motion.error());
    V end = motion->foot;
    if (walk && motion->obstacle && glm::length(drive) > 0) {
        const auto stepped = motor.stair(start, dt * drive, end);
        if (!stepped)
            return std::unexpected(stepped.error());
        if (motor.interactions && *stepped != end) {
            // The direct slide was speculative. Only its alternative won.
            motor.interactions->count = priorCount;
            motor.interactions->obstruction = prior;
        }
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
} // namespace character_detail

using namespace character_detail;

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
    Motor motor = align(view, config_, slopeCos_, pose, acceleration, gravity, input.yaw);
    const auto initial = prepare(motor, pose, input.stance);
    if (!initial) {
        previous_ = current_;
        return {initial.error(), StanceChange::unchanged};
    }
    previous_ = current_;
    // A grounded tangent from the previous local frame is not takeoff
    // velocity, even when curvature makes its projection positive.
    const float oldSpeed = support_ == Support::grounded ? 0.f : glm::dot(velocity_, pose.up);
    const auto update = integrate(motor, *initial, oldSpeed, input.velocity, input.jumpSpeed, gravity);
    if (!update)
        return {update.error(), StanceChange::unchanged};
    publish(*update);
    return {Status::advanced, update->change};
}

void CharacterController::publish(const Update &update) {
    current_ = update.pose;
    support_ = update.support;
    velocity_ = update.velocity;
}

CharacterPose CharacterController::sample(double alpha) const {
    return interpolate(previous_, current_, alpha);
}

CharacterPose interpolate(const CharacterPose &previous_, const CharacterPose &current_, double alpha) {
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
