#include "engine/physics/character_obstacles.hpp"
#include <cassert>

namespace omg::physics::character_detail {
namespace {
using M = glm::mat3;
bool moved(const rigid::State &s) {
    return s.current.center != s.previous.center || s.current.rotation != s.previous.rotation;
}
bool solid(const rigid::PartView &part, const Interactions &ctx) {
    return part.filter.layer == rigid::Layer::core && (part.filter.mask & 1u) &&
           part.filter.group && ctx.exclude != part.state.handle;
}

template <class F>
void visit(const Motor &m, const Interactions &ctx, const rigid::MovingShape &mover, F &&fn) {
    const D halfAxis = m.frame.axes[2] * double(std::get<rigid::Capsule>(mover.shape).halfLength);
    const D extent = glm::abs(halfAxis) + double(m.radius() + tolerance);
    const D start = m.world(mover.center), end = start + m.frame.offset(mover.velocity);
    const M local(glm::transpose(m.frame.axes));
    auto inspect = [&](const rigid::PartView &part) {
        // During transport the moving bodies have already been swept in
        // relative motion. Their end poses apply only to subsequent input.
        if (!solid(part, ctx) || (ctx.checkingTransport && moved(part.state)))
            return;
        const auto &pose = part.state.current;
        const M axes = local * glm::mat3_cast(pose.rotation);
        const V center = m.frame.point(pose.center) + axes * part.offset;
        fn(rigid::MovingShape{part.shape, center, axes * part.axes, {}, {}},
           BodySource{part.state, part.inverseMass});
    };
    ctx.world.visitParts(glm::min(start, end) - extent, glm::max(start, end) + extent, &inspect,
                         [](void *arg, const rigid::PartView &part) {
                             (*static_cast<decltype(inspect) *>(arg))(part);
                         });
    auto visitDoor = [&](const DoorPose &door) {
        const auto &hinge = door.leaf.hinge();
        const M turn = local * M(hinge.axes) * glm::mat3_cast(glm::angleAxis(door.angle, vertical));
        for (const auto &box : door.leaf.boxes()) {
            const rigid::Shape shape = rigid::Box{box.half};
            const auto center = m.frame.point(hinge.origin) + turn * box.center;
            fn(rigid::MovingShape{shape, center, turn, {}, {}}, DoorSource{});
        }
    };
    if (ctx.door)
        visitDoor(*ctx.door);
    for (const auto &leaf : ctx.leaves)
        visitDoor({leaf, leaf.angle(), DoorStatus::unchanged});
}
} // namespace

// A body may have crossed the entire character since its last
// tick. Sweep the published interval before testing input against its end.
Trial<std::optional<Arrival>> incoming(const Motor &m, const Interactions &ctx, V carry,
                                       std::optional<rigid::BodyHandle> pusher) {
    const rigid::Shape capsule = m.capsule();
    const rigid::MovingShape passenger{capsule, vertical * (m.height * .5f), M(1), carry, {}};
    const D extent = glm::abs(m.frame.axes[2]) * double(m.height * .5f - m.cfg.radius) + double(m.radius());
    const D center = m.world(passenger.center), end = center + m.frame.offset(carry);
    const M local(glm::transpose(m.frame.axes));
    std::optional<Arrival> displacement;
    float first = 1;
    bool exhausted = false;
    auto inspect = [&](const rigid::PartView &part) {
        const auto &s = part.state;
        if (!solid(part, ctx) || !moved(s) || pusher == s.handle)
            return;
        const auto &prior = s.previous;
        const M start = local * glm::mat3_cast(prior.rotation);
        const V origin = m.frame.point(prior.center);
        const V travel = V(glm::transpose(m.frame.axes) * (s.current.center - prior.center));
        const V offset = start * part.offset;
        auto turn = glm::normalize(s.current.rotation * glm::conjugate(prior.rotation));
        if (turn.w < 0)
            turn = -turn;
        const V vector(turn.x, turn.y, turn.z);
        const float halfSine = glm::length(vector);
        const V spin = local * vector * (halfSine > tolerance ? 2 * std::atan2(halfSine, turn.w) / halfSine : 2.f);
        const rigid::MovingShape moving{part.shape, origin + offset, start * part.axes, travel, spin, offset};
        const auto result = rigid::sweepMotion(passenger, moving, first, m.cfg.skin);
        exhausted |= std::holds_alternative<rigid::SweepExhausted>(result);
        const auto *hit = std::get_if<rigid::Impact>(&result);
        if (!hit || hit->time >= first)
            return;
        const float left = 1 - hit->time;
        const V arm = hit->b - origin - travel * hit->time;
        const auto angle = glm::length(spin);
        const V finalArm = angle > tolerance ? glm::angleAxis(angle * left, spin / angle) * arm : arm;
        // Impact.normal points from the character towards the incoming
        // body. Carry the character along the opposite (outward) axis.
        const V outward = -hit->normal;
        const float distance = glm::dot(left * (travel - carry) + finalArm - arm, outward);
        if (distance > tolerance) {
            first = hit->time;
            displacement = Arrival{{first, outward, origin + travel + finalArm,
                                    false, BodySource{s, part.inverseMass}}, distance * outward};
        }
    };
    ctx.world.visitParts(glm::min(center, end) - extent, glm::max(center, end) + extent, &inspect,
                         [](void *p, const rigid::PartView &v) {
                             (*static_cast<decltype(inspect) *>(p))(v);
                         });
    if (exhausted)
        return std::unexpected(Status::sweepExhausted);
    return displacement;
}

Status separate(const Motor &m, const Interactions &ctx, const rigid::MovingShape &mover,
                float &depth, V &correction) {
    Status status = Status::advanced;
    visit(m, ctx, mover, [&](const rigid::MovingShape &target, auto) {
        const auto gap = rigid::continuous_detail::separation(mover, target);
        if (-gap.distance > depth) {
            if (gap.axis == V(0)) {
                // Coincident rounded cores do not define a unique escape axis.
                status = Status::trapped;
                return;
            }
            depth = -gap.distance;
            correction = -gap.axis * depth;
        }
    });
    return status;
}

Trial<Hit> obstacles(const Motor &m, const Interactions &ctx, const rigid::MovingShape &mover) {
    Hit best;
    bool exhausted = false;
    visit(m, ctx, mover, [&](const rigid::MovingShape &target, auto source) {
        const auto result = rigid::sweepLinear(mover, target, 1);
        exhausted |= std::holds_alternative<rigid::SweepExhausted>(result);
        if (const auto *p = std::get_if<rigid::Impact>(&result);
            p && (!best || p->time < best->fraction ||
                  (p->time == best->fraction && -p->normal.z > best->normal.z)))
            best = Contact{p->time, -p->normal, p->b, false, source};
    });
    if (exhausted)
        return std::unexpected(Status::sweepExhausted);
    return best;
}

Status record(Interactions &ctx, const Motor &m, const Contact &hit, V velocity) {
    const auto *body = std::get_if<BodySource>(&hit.source);
    if (hit.normal.z < m.limit && !std::holds_alternative<TriangleSource>(hit.source))
        ctx.obstruction = Obstruction::blocked;
    if (!body || !body->inverseMass)
        return Status::advanced;
    const auto &state = body->state.get();
    const D point = m.world(hit.point);
    const V n = glm::normalize(-V(m.frame.offset(hit.normal)));
    const V relative = ctx.transport + V(m.frame.offset(velocity)) - pointVelocity(state, point);
    const float approach = glm::dot(relative, n);
    if (approach <= 0)
        return Status::advanced;
    const float magnitude = approach / (1.f / ctx.config.mass + body->inverseMass);
    const float cap = ctx.config.maxPushForce * m.cfg.fixedDelta;
    float used = 0;
    for (auto &request : ctx.requests.first(ctx.count)) {
        used += glm::length(request.impulse);
        // One trial belongs to one tick and one character. Repeated plane
        // projections are not additional physical impacts at that point.
        if (request.target == state.handle && glm::length(request.point - point) <= m.cfg.skin)
            return Status::advanced;
    }
    if (used >= cap)
        return Status::advanced;
    if (ctx.count == ctx.requests.size())
        return Status::pushCapacity;
    ctx.requests[ctx.count++] = {ctx.tick, ctx.id, state.handle, point, n, n * std::min(magnitude, cap - used)};
    return Status::advanced;
}
} // namespace omg::physics::character_detail
