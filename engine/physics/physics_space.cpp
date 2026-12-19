#include "engine/physics/physics_space.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace omg::physics::rigid {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
using Level = world::Fidelity;

bool finite(D v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

void validate(const MotionState &s) {
    if (!finite(s.pose.center) || !finite(s.velocity) || !finite(s.spin) ||
        !(std::abs(glm::length(s.pose.rotation) - 1.f) < 1.e-5f))
        throw std::invalid_argument("invalid motion at space boundary");
}

Level select(double distance, std::optional<Level> last) {
    if (distance <= 128 || (last == Level::Local && distance <= 148))
        return Level::Local;
    if (distance <= 512 || (last && *last != Level::Distant && distance <= 532))
        return Level::Street;
    return Level::Distant;
}
} // namespace

LocalGrid::LocalGrid(LocalFrame frame, D velocity, D spin, D acceleration, D angularAcceleration)
    : frame_(frame), velocity_(velocity), spin_(spin), acceleration_(acceleration),
      angularAcceleration_(angularAcceleration) {
    if (!finite(frame.origin) || !finite(velocity) || !finite(spin) || !finite(acceleration) ||
        !finite(angularAcceleration) || !(glm::determinant(frame.axes) > 0))
        throw std::invalid_argument("invalid vehicle motion");
    const auto metric = glm::transpose(frame.axes) * frame.axes;
    for (int i = 0; i < 3; ++i)
        if (!(glm::length(metric[i] - glm::dmat3(1)[i]) < 1.e-9))
            throw std::invalid_argument("invalid vehicle basis");
}

MotionState LocalGrid::enter(MotionState world) const {
    validate(world);
    const D r = world.pose.center - frame_.origin;
    const auto toLocal = glm::transpose(frame_.axes);
    const auto q = glm::quat_cast(toLocal) * glm::dquat(world.pose.rotation);
    return {{toLocal * r, glm::quat(glm::normalize(q))},
            V(toLocal * (D(world.velocity) - velocity_ - glm::cross(spin_, r))),
            V(toLocal * (D(world.spin) - spin_))};
}

glm::vec3 Gravity::referenceAcceleration() const {
    if (!movingFrame())
        throw std::logic_error("no moving frame");
    return V(glm::transpose(grid_->frame().axes) * D(acceleration_));
}

MotionState LocalGrid::leave(MotionState local) const {
    validate(local);
    const D r = frame_.axes * local.pose.center;
    const auto q = glm::quat_cast(frame_.axes) * glm::dquat(local.pose.rotation);
    return {{frame_.origin + r, glm::quat(glm::normalize(q))},
            V(frame_.axes * D(local.velocity) + velocity_ + glm::cross(spin_, r)),
            V(frame_.axes * D(local.spin) + spin_)};
}

D LocalGrid::acceleration(D r, D velocity, D worldAcceleration) const {
    const auto toLocal = glm::transpose(frame_.axes);
    const D omega = toLocal * spin_;
    return toLocal * (worldAcceleration - acceleration_) - 2. * glm::cross(omega, velocity) -
           glm::cross(omega, glm::cross(omega, r)) - glm::cross(toLocal * angularAcceleration_, r);
}

PhysicsBubble::PhysicsBubble(World &physics, double fixedDelta) : physics_(physics), dt_(fixedDelta) {
    if (!(dt_ > 0 && std::isfinite(dt_)))
        throw std::invalid_argument("invalid bubble tick duration");
}

void PhysicsBubble::add(Body body, std::uint64_t revision, bool player) {
    const auto it = std::ranges::lower_bound(entries_, body.id, {}, &Entry::id);
    if (!body.id || (it != entries_.end() && it->id == body.id) || !revision ||
        body.motion != Motion::dynamic)
        throw std::invalid_argument("invalid dynamic bubble member");
    const auto i = it - entries_.begin();
    const auto size = entries_.size() + 1;
    const auto radius = World::radius(body);
    if (size > entries_.capacity()) {
        entries_.reserve(size * 2);
        plan_.reserve(size * 2);
        order_.reserve(size * 2);
    }
    const WorldRecord record{body.id, {body.pose, body.velocity, body.spin}, revision, tick_};
    plan_.resize(size);
    order_.resize(size);
    entries_.insert(entries_.begin() + i, Entry{body.id,
                                                std::move(body.parts),
                                                body.filter,
                                                body.material,
                                                body.continuous,
                                                body.allowSleep,
                                                player,
                                                revision,
                                                radius,
                                                record,
                                                {}});
}

std::size_t PhysicsBubble::index(BodyId id) const {
    const auto it = std::ranges::lower_bound(entries_, id, {}, &Entry::id);
    if (it == entries_.end() || it->id != id)
        throw std::invalid_argument("unknown bubble member");
    return std::size_t(it - entries_.begin());
}

Level PhysicsBubble::tier(BodyId id) const {
    return entries_[index(id)].tier.value_or(Level::Distant); // registered, awaiting first activation
}

std::optional<BodyHandle> PhysicsBubble::handle(BodyId id) const {
    if (const auto *h = std::get_if<BodyHandle>(&entries_[index(id)].owner))
        return *h;
    return std::nullopt;
}

std::optional<WorldRecord> PhysicsBubble::record(BodyId id) const {
    if (const auto *r = std::get_if<WorldRecord>(&entries_[index(id)].owner))
        return *r;
    return std::nullopt;
}

void PhysicsBubble::write(WorldRecord record) {
    auto &e = entries_[index(record.id)];
    auto *owner = std::get_if<WorldRecord>(&e.owner);
    if (!owner || record.shapeRevision != e.revision || record.tick < owner->tick)
        throw std::invalid_argument("stale or physics-owned world record");
    validate(record.state);
    *owner = record;
}

void PhysicsBubble::replaceShape(BodyId id, std::vector<Part> parts, std::uint64_t revision) {
    auto &entry = entries_[index(id)];
    if (revision <= entry.revision)
        throw std::invalid_argument("stale bubble geometry");
    const auto radius = World::radius({id, parts, read(entry).pose});
    if (auto *handle = std::get_if<BodyHandle>(&entry.owner))
        physics_.replaceShape(*handle, parts);
    else
        std::get<WorldRecord>(entry.owner).shapeRevision = revision;
    entry.parts = std::move(parts);
    entry.radius = radius;
    entry.revision = revision;
}

MotionState PhysicsBubble::read(const Entry &e) const {
    if (const auto *r = std::get_if<WorldRecord>(&e.owner))
        return r->state;
    const auto bodies = physics_.snapshot().bodies;
    const auto it = std::ranges::lower_bound(bodies, e.id, {}, &State::id);
    assert(it != bodies.end() && it->handle == std::get<BodyHandle>(e.owner));
    return {it->current, it->velocity, it->spin};
}

Sweep PhysicsBubble::prefetch(BodyId id) const {
    const auto &e = entries_[index(id)];
    const auto state = read(e);
    // Request a half second of travel in addition to the upcoming tick.
    return {state.pose.center, state.pose.center + (dt_ + .5) * D(state.velocity), e.radius + .0005f};
}

std::size_t PhysicsBubble::root(std::size_t i) {
    while (plan_[i].root != i) {
        plan_[i].root = plan_[plan_[i].root].root;
        i = plan_[i].root;
    }
    return i;
}

void PhysicsBubble::join(std::size_t i, std::size_t j) {
    i = root(i);
    j = root(j);
    const auto lo = std::min(i, j), hi = std::max(i, j);
    plan_[hi].root = lo;
    plan_[lo].level = std::min(plan_[lo].level, plan_[hi].level);
}

void PhysicsBubble::promoteSweeps() {
    // One tick of relative motion. The enclosing sphere includes every
    // compound orientation. This pass only promotes, it never emits impulses.
    std::iota(order_.begin(), order_.end(), std::size_t{});
    std::ranges::sort(order_, {}, [&](auto i) { return plan_[i].lo; });
    for (std::size_t k = 0; k < order_.size(); ++k) {
        const auto i = order_[k];
        const auto &x = entries_[i];
        const auto &a = plan_[i];
        for (std::size_t l = k + 1; l < order_.size(); ++l) {
            const auto j = order_[l];
            const auto &y = entries_[j];
            const auto &b = plan_[j];
            if (b.lo > a.hi)
                break;
            if (!(x.filter.group & y.filter.mask) || !(y.filter.group & x.filter.mask) ||
                x.filter.layer == Layer::trigger || y.filter.layer == Layer::trigger)
                continue;
            const D r = b.state.pose.center - a.state.pose.center;
            const D travel = b.travel - a.travel;
            const double approach = -glm::dot(r, travel);
            if (approach <= 0)
                continue;
            const D closest = r + travel * std::min(1., approach / glm::dot(travel, travel));
            const double radius = double(x.radius) + y.radius;
            if (glm::dot(closest, closest) <= radius * radius) {
                plan_[root(i)].level = Level::Local;
                plan_[root(j)].level = Level::Local;
            }
        }
    }
}

BubbleStatus PhysicsBubble::update(std::uint64_t tick, D observer, const CoverageQuery &coverage,
                                   std::span<const ConstraintLink> links) {
    if (tick < tick_ || !finite(observer) || !coverage)
        throw std::invalid_argument("invalid bubble schedule");
    const auto freeze = [&] {
        for (auto &e : entries_)
            if (auto *r = std::get_if<WorldRecord>(&e.owner))
                r->tick = tick;
        tick_ = tick;
        frozen_ = true;
        return BubbleStatus::waitingForCoverage;
    };
    bool pending = false;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const auto &e = entries_[i];
        auto state = read(e);
        if (auto *record = std::get_if<WorldRecord>(&e.owner)) {
            if (tick < record->tick)
                throw std::invalid_argument("world record ahead of bubble clock");
            // Only the middle tier advances kinematically. A dormant or
            // frozen interval never accumulates any integration debt.
            if (e.tier == Level::Street && (frozen_ || tick > record->tick)) {
                const double elapsed = frozen_ ? dt_ : dt_ * double(tick - record->tick);
                const D next = state.pose.center + D(state.velocity) * elapsed;
                if (coverage({state.pose.center, next, e.radius + .0005f}) == Coverage::pending)
                    pending = true;
                else if (!frozen_) {
                    state.pose.center = next;
                    const double rate = glm::length(D(state.spin));
                    if (rate > 0) {
                        auto turn = glm::angleAxis(rate * elapsed, D(state.spin) / rate);
                        state.pose.rotation =
                            glm::quat(glm::normalize(turn * glm::dquat(state.pose.rotation)));
                    }
                }
            }
        }
        const auto pos = state.pose.center;
        const auto level = e.player ? Level::Local : select(glm::length(pos - observer), e.tier);
        const bool dormant = level == Level::Distant && e.tier == Level::Distant;
        const auto travel = dormant ? D(0) : D(state.velocity) * dt_;
        plan_[i] = {state,
                    i,
                    level,
                    travel,
                    std::min(pos.x, pos.x + travel.x) - e.radius,
                    std::max(pos.x, pos.x + travel.x) + e.radius};
    }
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (const auto *h = std::get_if<BodyHandle>(&entries_[i].owner))
            join(i, index(physics_.island(*h)));
    for (auto [a, b] : links)
        join(index(a), index(b));
    promoteSweeps();

    // Preflight every activation before relinquishing either owner.
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const auto &s = plan_[i].state;
        if (std::holds_alternative<WorldRecord>(entries_[i].owner) && plan_[root(i)].level == Level::Local &&
            coverage({s.pose.center, s.pose.center + dt_ * D(s.velocity), entries_[i].radius + .0005f}) ==
                Coverage::pending) {
            return freeze();
        }
    }

    if (pending)
        return freeze();
    auto needed = physics_.snapshot().bodies.size();
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        needed -= std::holds_alternative<BodyHandle>(entries_[i].owner);
        needed += plan_[root(i)].level == Level::Local;
    }
    if (needed > physics_.capacity())
        return BubbleStatus::insufficientCapacity;

    // Release outgoing handles first. A full world can exchange a resident
    // for a lower-ID arrival without an extra slot or order-dependent failure.
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        auto &e = entries_[i];
        const auto level = plan_[root(i)].level;
        if (level == Level::Local)
            continue;
        if (auto *h = std::get_if<BodyHandle>(&e.owner))
            physics_.destroy(*h);
        e.owner = WorldRecord{e.id, plan_[i].state, e.revision, tick};
        e.tier = level;
    }
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        auto &e = entries_[i];
        if (plan_[root(i)].level != Level::Local)
            continue;
        if (std::holds_alternative<WorldRecord>(e.owner)) {
            const auto &s = plan_[i].state;
            e.owner = physics_.create({e.id, e.parts, s.pose, s.velocity, s.spin, Motion::dynamic, e.filter,
                                       e.material, e.continuous, e.allowSleep});
        }
        e.tier = Level::Local;
    }
    tick_ = tick;
    frozen_ = false;
    return BubbleStatus::ready;
}
} // namespace omg::physics::rigid
