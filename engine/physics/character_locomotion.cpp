#include "engine/physics/character_climb.hpp"

namespace omg::physics {
namespace {
using namespace character_detail;
using State = LocomotionState;
using Water = std::optional<Submerged>;

Trial<Water> sampleWater(const WaterQuery &query, D p, V up, std::uint64_t tick) {
    const auto result = query(p, up, tick);
    if (std::holds_alternative<Pending>(result))
        return std::unexpected(Status::waitingForCoverage);
    if (const auto *w = std::get_if<Submerged>(&result)) {
        if (!w->waterId || !std::isfinite(glm::length(w->surface)) ||
            !std::isfinite(glm::length(w->flow)) || !(std::abs(glm::length(w->normal) - 1) < 1.e-4f) ||
            !(glm::dot(w->normal, up) > 0 && w->depth >= 0 && std::isfinite(w->depth) &&
              w->immersion >= 0 && w->immersion <= 1 && w->density > 0 && std::isfinite(w->density)))
            throw std::invalid_argument("invalid submerged sample");
        return *w;
    }
    return std::nullopt;
}

bool afloat(State s) { return s == State::Swimming || s == State::Underwater; }

State classify(Support support, State prior, const Water &water, const LocomotionConfig &c,
               float height, float dive) {
    if (water) {
        const float depth = water->depth;
        // A surfacing swimmer may overshoot the waterline. Without a bed
        // to stand on, remain buoyant until the feet actually clear water.
        if (depth >= (afloat(prior) ? c.swimExit : c.swimEnter) ||
            (afloat(prior) && support == Support::airborne && depth > c.wetExit)) {
            const float head = height - (prior == State::Underwater ? .08f : 0.f);
            return dive < 0 || depth >= head ? State::Underwater : State::Swimming;
        }
        const bool wet = prior == State::Wading || afloat(prior);
        if (support == Support::grounded && depth >= (wet ? c.wetExit : c.wetEnter))
            return State::Wading;
    }
    if (support == Support::grounded)
        return State::Grounded;
    return support == Support::tooSteep ? State::Sliding : State::Airborne;
}

V approach(V current, V desired, float budget) {
    const V delta = desired - current;
    const float distance = glm::length(delta);
    return distance <= budget ? desired : current + delta * (budget / distance);
}

V drive(const LocomotionConfig &c, State state, const Start &start, V velocity, V wish,
        const LocomotionInput &input, const Water &water, const FrictionQuery &query, std::uint64_t tick) {
    const float dt = c.body.fixedDelta;
    const V up = start.pose.up;
    const V current = tangent(velocity, up);
    const bool sprint = input.gait == Gait::Sprint;
    const float pace = input.paceSpeed.value_or(sprint ? c.sprint : input.gait == Gait::Walk ? c.walk : c.jog);
    if (state == State::Airborne) {
        const float limit = sprint ? c.sprint : input.paceSpeed.value_or(c.sprint);
        return approach(current, wish * limit, dt * c.airControl * glm::length(wish));
    }
    if (state == State::Sliding) {
        // Keep existing downhill momentum. Limit only the steering increment.
        return current + wish * (c.airControl * dt);
    }
    const float friction = query(start.pose.foot, up, tick);
    if (!(friction >= 0 && std::isfinite(friction)))
        throw std::invalid_argument("invalid support friction");
    const float speed = start.pose.stance == Stance::crouching
        ? c.crouch * (input.paceSpeed.value_or(c.jog) / c.jog)
        : sprint && state != State::Wading ? c.sprint : pace;
    V target = wish * speed;
    if (state == State::Wading) {
        const float resistance = c.drag * water->immersion;
        target = (target + resistance * tangent(water->flow, up)) / (1 + resistance);
    }
    const bool brake = glm::dot(target - current, current) < 0;
    return approach(current, target, friction * dt * (brake ? c.braking : c.acceleration));
}

Trial<Update> swim(const Motor &m, const Start &start, V velocity, V wish, const Submerged &w,
                   const LocomotionConfig &c, float gravity, float verticalInput) {
    const float dt = m.cfg.fixedDelta;
    const V up = start.pose.up;
    const float buoyancy = gravity * (w.density / c.bodyDensity * w.immersion - 1);
    const V thrust = c.swimThrust * (wish + verticalInput * up);
    // Implicit linear drag in the water frame. The equilibrium immersion
    // follows from displaced mass, independent of absolute surface height.
    const V next = w.flow + (velocity - w.flow + dt * (up * buoyancy + thrust)) / (1 + dt * c.drag);
    const V delta = V(glm::transpose(m.frame.axes) * D(next)) * dt;
    const auto motion = m.slide(start.position, delta);
    if (!motion)
        return std::unexpected(motion.error());
    auto pose = start.pose;
    pose.foot = m.world(motion->foot);
    return Update{pose, start.change, V(m.frame.offset(motion->foot - start.position)) / dt,
                  Support::airborne};
}
} // namespace

CharacterLocomotion::CharacterLocomotion(CharacterPose initial, LocomotionConfig c)
    : controller_(initial, c.body), config_(c) {
    for (float v : {c.walk, c.jog, c.sprint, c.crouch, c.acceleration, c.braking, c.airControl,
                    c.jumpSpeed, c.slopeHysteresisDegrees, c.minClimb, c.maxVault, c.maxMantle,
                    c.reach, c.vaultThickness, c.climbSpeed, c.wetEnter, c.wetExit, c.swimEnter,
                    c.swimExit, c.bodyDensity, c.drag, c.swimThrust})
        if (!(v > 0 && std::isfinite(v)))
            throw std::invalid_argument("invalid locomotion parameter");
    if (!(c.slopeHysteresisDegrees < c.body.maxSlopeDegrees && c.minClimb > c.body.stepHeight &&
          c.minClimb <= c.maxVault && c.maxVault <= c.maxMantle && c.wetExit < c.wetEnter &&
          c.wetEnter < c.swimExit && c.swimExit < c.swimEnter))
        throw std::invalid_argument("invalid locomotion thresholds");
}

LocomotionResult CharacterLocomotion::step(const rigid::StaticView &view, const rigid::Gravity &field,
                                            const LocomotionEnvironment &env, LocomotionInput input) {
    validate(env, input);
    return advance(view, field, env, input, nullptr);
}

void CharacterLocomotion::validate(const LocomotionEnvironment &env, LocomotionInput input) {
    using namespace character_detail;
    if (!(glm::length(input.move) <= 1 + tolerance && std::abs(input.swimVertical) <= 1 &&
          std::isfinite(input.yaw) && input.gait >= Gait::Walk && input.gait <= Gait::Crouch &&
          (!input.paceSpeed || (*input.paceSpeed >= LocomotionInput::minPace &&
                                *input.paceSpeed <= LocomotionInput::maxPace)) &&
          env.water && env.friction))
        throw std::invalid_argument("invalid locomotion input or sampling contract");
}

LocomotionResult CharacterLocomotion::advance(const rigid::StaticView &view, const rigid::Gravity &field,
                                              const LocomotionEnvironment &env, LocomotionInput input,
                                              character_detail::Interactions *interactions) {
    using namespace character_detail;
    const auto &c = config_;
    auto pose = controller_.current();
    const V velocity = controller_.velocity();
    const V acceleration = field.at(pose.foot, velocity);
    // Cabin orientation follows physical gravity. The floor supplies the
    // static reaction; free motion also sees frame acceleration and spin.
    const V reference = field.movingFrame() ? field.referenceAcceleration() : acceleration;
    const float magnitude = glm::length(reference);
    if (!(magnitude > 0 && std::isfinite(magnitude) && std::isfinite(glm::length(acceleration))))
        throw std::domain_error("locomotion requires finite nonzero gravity");

    const float limit = state_ == State::Sliding
        ? std::cos(glm::radians(c.body.maxSlopeDegrees - c.slopeHysteresisDegrees))
        : controller_.slopeCos_;
    Motor motor = align(view, c.body, limit, pose, reference, magnitude, input.yaw);
    motor.interactions = interactions;
    const float gravity = -glm::dot(acceleration, pose.up);
    const V drift = tangent(acceleration - reference, pose.up) * c.body.fixedDelta;
    auto freeze = [&](Status status) {
        controller_.previous_ = controller_.current_;
        return LocomotionResult{status, state_, state_, Action::none, {}, StanceChange::unchanged};
    };
    auto water = sampleWater(env.water, pose.foot, pose.up, tick_);
    if (!water)
        return freeze(water.error());

    // No member writes until both the start and the proposed destination
    // have known water and static coverage, including action timers.
    auto path = traversal_;
    unsigned grace = coyote_, buffered = buffer_;
    Action action = Action::none;
    std::optional<ClimbRejection> rejection;
    State mode = state_;
    auto simulate = [&]() -> Trial<Update> {
        if (path) {
            auto progress = follow(motor, pose, *path, c.climbSpeed);
            if (!progress)
                return std::unexpected(progress.error());
            action = progress->action;
            rejection = progress->reason;
            if (action != Action::progressing)
                path.reset();
            else if (input.climb || input.jump) {
                action = Action::rejected;
                rejection = ClimbRejection::wrongState;
            }
            return progress->motion;
        }

        const Stance stance = input.gait == Gait::Crouch ? Stance::crouching : Stance::standing;
        auto start = prepare(motor, pose, stance);
        if (!start)
            return std::unexpected(start.error());
        start->pose.foot = motor.world(start->position);
        // A buffered jump has just been armed at the contact point. Its
        // upward velocity takes precedence over the still-touching probe.
        const bool lifting = state_ == State::Airborne && glm::dot(velocity, pose.up) > 0;
        mode = classify(lifting ? Support::airborne : start->ground.support, state_, *water, c,
                        motor.height, input.swimVertical);
        const V wish = tangent(input.move, pose.up);
        if (input.climb) {
            if (mode == State::Grounded || mode == State::Swimming || mode == State::Wading) {
                const V local = horizontal(V(glm::transpose(motor.frame.axes) * D(wish)));
                const V direction = glm::length(local) > tolerance ? glm::normalize(local) : V(1, 0, 0);
                const auto plan = detect(motor, start->position, direction, c, mode == State::Swimming);
                if (!plan)
                    return std::unexpected(plan.error());
                if (const auto *route = std::get_if<Traversal>(&*plan)) {
                    path = *route;
                    action = Action::started;
                    auto first = start->pose;
                    first.stance = path->stance;
                    return Update{first, first.stance == controller_.current().stance
                                             ? StanceChange::unchanged : StanceChange::changed,
                                  {}, Support::airborne};
                }
                rejection = std::get<ClimbRejection>(*plan);
            } else {
                rejection = ClimbRejection::wrongState;
            }
            action = Action::rejected;
        }

        if (afloat(mode)) {
            if (input.jump)
                action = Action::rejected;
            const float verticalThrust = mode == State::Underwater ? input.swimVertical : 0.f;
            // Scale the horizontal stroke only. Divers must retain enough vertical
            // thrust to overcome buoyancy even at the slowest cruise setting.
            const float stroke = input.paceSpeed.value_or(c.jog) / c.jog;
            return swim(motor, *start, velocity + drift, wish * stroke, **water, c, gravity, verticalThrust);
        }
        const bool late = mode == State::Airborne && grace != 0;
        if (input.jump && !input.climb) {
            if (mode == State::Grounded || late) {
                action = Action::jumped;
            } else if (mode == State::Airborne && c.bufferTicks) {
                buffered = c.bufferTicks;
                action = Action::buffered;
            } else {
                action = Action::rejected;
            }
        }
        V desired = drive(c, mode, *start, velocity, wish, input, *water, env.friction, tick_);
        if (mode == State::Airborne || mode == State::Sliding || action == Action::jumped)
            desired += drift;
        const float oldSpeed = controller_.support() == Support::grounded ? 0.f : glm::dot(velocity, pose.up);
        return integrate(motor, *start, oldSpeed, desired, action == Action::jumped ? c.jumpSpeed : 0.f,
                         gravity, late);
    };

    auto update = simulate();
    if (!update)
        return freeze(update.error());
    auto endWater = sampleWater(env.water, update->pose.foot, pose.up, tick_);
    if (!endWater)
        return freeze(endWater.error());
    if ((afloat(mode) || afloat(state_)) && !path && action != Action::jumped &&
        (!*endWater || (**endWater).depth < c.swimExit)) {
        const auto shore = motor.ground(motor.frame.point(update->pose.foot), c.body.stepDownHeight);
        if (!shore)
            return freeze(shore.error());
        if (shore->support == Support::grounded) {
            update->pose.foot = motor.world(shore->foot);
            update->support = Support::grounded;
            update->velocity = tangent(update->velocity, pose.up);
            endWater = sampleWater(env.water, update->pose.foot, pose.up, tick_);
            if (!endWater)
                return freeze(endWater.error());
        }
    }
    State next = path ? path->state : classify(update->support, mode, *endWater, c, motor.height,
                                               input.swimVertical);
    if (next == State::Grounded && buffered && action != Action::jumped) {
        update->velocity = tangent(update->velocity, pose.up) + pose.up * c.jumpSpeed;
        update->support = Support::airborne;
        action = Action::jumped;
        rejection.reset();
        next = State::Airborne;
    }
    if (next != State::Airborne || action == Action::jumped || action == Action::aborted) {
        grace = buffered = 0;
    } else {
        if (state_ == State::Grounded && mode != State::Sliding)
            grace = c.coyoteTicks;
        else if (grace)
            --grace;
        if (buffered && action != Action::buffered)
            --buffered;
    }
    const LocomotionResult result{Status::advanced, state_, next, action, rejection, update->change};
    controller_.previous_ = controller_.current_;
    controller_.publish(*update);
    state_ = next;
    traversal_ = path;
    coyote_ = grace;
    buffer_ = buffered;
    ++tick_;
    return result;
}
} // namespace omg::physics
