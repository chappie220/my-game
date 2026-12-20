#include "engine/physics/character_obstacles.hpp"

namespace omg::physics {
using namespace character_detail;

void CharacterController::transfer(const rigid::LocalGrid &grid, bool entering) {
    auto transform = [&](CharacterPose &pose, V velocity) {
        const rigid::MotionState s{{pose.foot, glm::normalize(glm::quat_cast(basis(pose)))}, velocity, {}};
        const auto converted = entering ? grid.enter(s) : grid.leave(s);
        pose.foot = converted.pose.center;
        const auto axes = entering ? glm::transpose(grid.frame().axes) : grid.frame().axes;
        pose.up = glm::normalize(V(axes * D(pose.up)));
        pose.forward = glm::normalize(tangent(V(axes * D(pose.forward)), pose.up));
        return converted.velocity;
    };
    transform(previous_, {});
    velocity_ = transform(current_, velocity_);
}

void CharacterController::carry(D foot, glm::quat turn, V previousPointVelocity) {
    current_.foot = foot;
    current_.up = turn * current_.up;
    current_.forward = turn * current_.forward;
    velocity_ = turn * (velocity_ - previousPointVelocity);
}

void CharacterController::inherit(const CharacterPose &previous, V pointVelocity) {
    previous_ = previous;
    velocity_ += pointVelocity;
}

CharacterCoupling::CharacterCoupling(BodyId id, CharacterPose initial, CouplingConfig config)
    : id_(id), config_(config), locomotion_(initial, config.locomotion) {
    if (!id || !(config.mass > 0 && std::isfinite(config.mass) &&
                 config.maxPushForce > 0 && std::isfinite(config.maxPushForce * config.locomotion.body.fixedDelta)))
        throw std::invalid_argument("invalid character coupling parameters");
}

void CharacterCoupling::seatPose(CharacterPose pose, V velocity, bool seated) {
    auto &motor = locomotion_.controller_;
    motor.previous_ = seated && seated_ ? motor.current_ : pose;
    motor.current_ = pose;
    motor.velocity_ = velocity;
    motor.support_ = seated ? Support::airborne : Support::grounded;
    locomotion_.state_ = seated ? LocomotionState::Airborne : LocomotionState::Grounded;
    locomotion_.traversal_.reset();
    locomotion_.coyote_ = locomotion_.buffer_ = 0;
    anchor_.reset();
    owner_ = revision_ = 0;
    seated_ = seated;
}

void CharacterCoupling::enter(const rigid::LocalGrid &grid) {
    if (seated_)
        throw std::logic_error("seated character cannot enter another grid");
    if (local_)
        throw std::logic_error("character already in a grid");
    locomotion_.controller_.transfer(grid, true);
    anchor_.reset();
    owner_ = revision_ = 0;
    local_ = true;
}

void CharacterCoupling::leave(const rigid::LocalGrid &grid) {
    if (!local_)
        throw std::logic_error("character not in a grid");
    locomotion_.controller_.transfer(grid, false);
    anchor_.reset();
    owner_ = revision_ = 0;
    local_ = false;
}

CoupledResult CharacterCoupling::step(const rigid::StaticView &scene, const rigid::World &world,
                                       const rigid::Gravity &gravity, const LocomotionEnvironment &env,
                                       LocomotionInput input, std::optional<DoorMotion> door,
                                       std::span<const DoorLeaf> leaves) {
    if (seated_)
        throw std::logic_error("seated character cannot walk");
    if (local_ != gravity.movingFrame())
        throw std::invalid_argument("character and gravity must share a space");
    CharacterLocomotion::validate(env, input);
    const auto &cfg = config_.locomotion.body;
    const auto &previous = controller().current();
    const auto rollback = [&](Status status) {
        locomotion_.controller_.freeze();
        const auto state = locomotion_.state();
        return CoupledResult{{status, state, state, Action::none, {}, StanceChange::unchanged},
                             Obstruction::clear, DoorStatus::unchanged,
                             anchor_ && world.alive(anchor_->handle) ? std::optional(anchor_->handle)
                                                                     : std::nullopt, {}};
    };
    auto next = locomotion_;
    Interactions ctx{world, config_, id_, next.tick(), requests_, {}, {}};
    ctx.leaves = leaves;
    auto motorAt = [&](const CharacterPose &pose) {
        return Motor{scene, cfg, {pose.foot, glm::dmat3(basis(pose))}, controller().slopeCos_,
                     pose.stance == Stance::standing ? cfg.standingHeight : cfg.crouchingHeight, &ctx};
    };
    auto motor = motorAt(previous);
    if (door) {
        auto proposal = turnDoor(motor, *door);
        if (!proposal)
            return rollback(proposal.error());
        ctx.door.emplace(*proposal);
    }

    const auto bodies = world.snapshot().bodies;
    const auto owner = bodies.empty() ? 0 : bodies.front().handle.owner;
    const auto *carrier = anchor_ ? world.state(anchor_->handle) : nullptr;
    if (carrier)
        ctx.exclude = carrier->handle;
    V transport{};
    glm::quat turn(1, 0, 0, 0);
    D destination = previous.foot;
    if (carrier) {
        const auto &p = carrier->current;
        destination = p.center + glm::dquat(p.rotation) * anchor_->foot;
        turn = glm::normalize(p.rotation * glm::conjugate(anchor_->rotation));
        transport = pointVelocity(*carrier, destination);
    }
    if (owner != owner_ || world.revision() != revision_) {
        const auto crossed = incoming(motor, ctx, motor.frame.point(destination));
        if (!crossed)
            return rollback(crossed.error());
        if (*crossed) {
            const auto &arrival = **crossed;
            const auto pusher = std::get<BodySource>(arrival.contact.source).state.get().handle;
            const auto status = record(ctx, motor, arrival.contact,
                                       glm::transpose(glm::mat3(motor.frame.axes)) * controller().velocity());
            if (status != Status::advanced)
                return rollback(status);
            destination += motor.frame.offset(arrival.displacement);
            // The redirected path must also clear any other moving body.
            const auto pinch = incoming(motor, ctx, motor.frame.point(destination), pusher);
            if (!pinch)
                return rollback(pinch.error());
            if (*pinch)
                return rollback(Status::trapped);
            ctx.obstruction = Obstruction::blocked;
        }
    }
    if (destination != previous.foot) {
        ctx.checkingTransport = true;
        const auto transportHit = motor.sweep({}, motor.frame.point(destination));
        ctx.checkingTransport = false;
        if (!transportHit)
            return rollback(transportHit.error());
        if (*transportHit)
            return rollback(Status::trapped);
    }
    ctx.exclude.reset();
    ctx.transport = transport;
    next.controller_.carry(destination, turn, carrier ? anchor_->velocity : V(0));
    const auto result = next.advance(scene, gravity, env, input, &ctx);
    if (result.status != Status::advanced)
        return rollback(result.status);

    std::optional<Anchor> support;
    const auto &pose = next.controller().current();
    if (next.controller().support() == Support::grounded) {
        const auto end = motorAt(pose);
        const auto ground = end.ground({}, 2 * cfg.skin);
        if (!ground)
            return rollback(ground.error());
        if (ground->contact) {
            const auto &hit = *ground->contact;
            if (const auto *body = std::get_if<BodySource>(&hit.source)) {
                const auto &s = body->state.get();
                const auto &p = s.current;
                const D localFoot = glm::inverse(glm::dquat(p.rotation)) * (pose.foot - p.center);
                transport = pointVelocity(s, end.world(hit.point));
                support = Anchor{s.handle, localFoot, p.rotation, transport};
                ctx.transport = transport;
                const V weight = gravity.at(pose.foot, next.controller().velocity()) * cfg.fixedDelta;
                const auto status = record(ctx, end, hit, V(glm::transpose(end.frame.axes) * D(weight)));
                if (status != Status::advanced)
                    return rollback(status);
            }
        }
        if (!support)
            transport = {};
    }

    next.controller_.inherit(previous, transport);
    locomotion_ = next;
    anchor_ = support;
    owner_ = owner;
    revision_ = world.revision();
    if (door)
        door->leaf.angle_ = ctx.door->angle;
    return {result, ctx.obstruction, ctx.door ? ctx.door->status : DoorStatus::unchanged,
            support ? std::optional(support->handle) : std::nullopt, ctx.requests.first(ctx.count), input.yaw};
}
} // namespace omg::physics
