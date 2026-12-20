#include "engine/physics/vehicle_tire.hpp"
#include "engine/physics/vehicle_righting.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <stdexcept>
namespace omg::physics::vehicle {
namespace {
using detail::Vehicle;
template <class V> bool finite(V v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
VehicleInput controls(VehicleInput i) {
    if (!std::isfinite(i.steer) || !std::isfinite(i.throttle) || !std::isfinite(i.brake))
        throw std::invalid_argument("non-finite vehicle input");
    i.steer = std::clamp(i.steer, -1.f, 1.f);
    i.throttle = std::clamp(i.throttle, 0.f, 1.f);
    i.brake = std::clamp(i.brake, 0.f, 1.f);
    return i;
}
} // namespace
VehicleCommandBuffer::VehicleCommandBuffer(std::size_t capacity) {
    commands_.reserve(capacity);
}
Command &VehicleCommandBuffer::push(VehicleHandle h, Action action) {
    if (commands_.size() == commands_.capacity())
        throw std::length_error("vehicle command buffer full");
    return commands_.emplace_back(Command{h, std::move(action)});
}
struct VehicleSystem::Impl {
    rigid::World &world;
    ResourceStore<Vehicle, VehicleTag> vehicles;
    std::vector<rigid::World::TrialMotion> motions;
    std::vector<ForceModule> modules;
    std::vector<VehicleEvent> events;
    std::vector<DoorLeaf> leaves;
    VehicleHooks hooks{};
    std::span<const CharacterCoupling> nearby;
    bool waiting{};
    bool ownsReporting;
    explicit Impl(rigid::World &w) : world(w), ownsReporting(w.impactCapacity() == 0) {
        motions.reserve(w.capacity());
        leaves.reserve(w.capacity() * maxDoors);
        world.trackImpacts(true);
        try {
            events.reserve(limit());
        } catch (...) {
            if (ownsReporting)
                world.trackImpacts(false);
            throw;
        }
    }
    std::size_t limit() const { return world.capacity() * (maxSeats + 1) + 2 * world.impactCapacity(); }
    bool busy(BodyId id) {
        bool found = false;
        vehicles.each([&](VehicleHandle, Vehicle &v) {
            found |= v.passengers.contains(id) || (v.cabin && v.cabin->contains(id));
        });
        return found;
    }
    void collisions(VehicleHandle h, const Vehicle &v) {
        const auto id = world.state(v.body)->id;
        const auto first = events.size();
        for (const auto &r : world.impacts()) {
            const bool a = r.a == id;
            const bool b = !r.streamed && r.b == id;
            if (!(a && r.appliedA) && !(b && r.appliedB))
                continue;
            const auto peer = a ? r.b : r.a;
            const auto normal = a ? r.normal : -r.normal;
            auto end = events.end();
            auto found = std::find_if(events.begin() + first, end, [&](auto &e) {
                auto &hit = std::get<CollisionEvent>(e);
                return hit.other == peer && hit.streamed == r.streamed;
            });
            if (found == end) {
                events.emplace_back(CollisionEvent{h, peer, r.point, normal,
                                                   a ? r.relativeVelocity : -r.relativeVelocity, r.impulse,
                                                   a ? r.motionB : r.motionA, r.streamed});
            } else {
                auto &hit = std::get<CollisionEvent>(*found);
                hit.impulse += r.impulse;
                hit.point += (r.point - hit.point) * (double(r.impulse) / hit.impulse);
            }
        }
    }
    ~Impl() {
        vehicles.each([&](VehicleHandle, Vehicle &v) { world.destroy(v.body); });
        if (ownsReporting)
            world.trackImpacts(false);
    }
    const Vehicle &get(VehicleHandle h) const {
        if (auto *v = vehicles.get(h))
            return *v;
        throw std::invalid_argument("stale vehicle read");
    }
    void collapse() {
        vehicles.each([](VehicleHandle, Vehicle &v) {
            v.pushes = {};
            v.pushUsed = 0;
            v.previous = v.current;
            if (v.cabin)
                v.cabin->freeze();
            for (auto &link : v.passengers.links)
                if (link.rider)
                    link.rider->freeze();
        });
    }
    CommandStatus dispatch(VehicleHandle h, Vehicle &v, Action &a) {
        if (std::holds_alternative<Destroy>(a)) {
            if (v.passengers.occupied() || (v.cabin && v.cabin->occupied()))
                return CommandStatus::occupied;
            world.destroy(v.body);
            if (!vehicles.erase(h))
                throw std::logic_error("vehicle handle invalidated during dispatch");
        } else if (auto *i = std::get_if<VehicleInput>(&a))
            v.latched = controls(*i);
        else if (std::holds_alternative<RequestRighting>(a))
            v.rightingRequested = true;
        else if (std::holds_alternative<RestartEngine>(a))
            v.restartRequested = true;
        else if (auto *imp = std::get_if<ApplyImpulse>(&a)) {
            if (!finite(imp->impulse) || !finite(imp->point))
                throw std::invalid_argument("invalid vehicle impulse");
            v.pending.force += imp->impulse;
            v.pending.torque += glm::cross(glm::vec3(imp->point - v.current.pose.center), imp->impulse);
        } else {
            auto spec = v.spec;
            if (auto *t = std::get_if<TuneWheel>(&a)) {
                if (t->index >= spec.count)
                    throw std::out_of_range("wheel index");
                spec.wheels[t->index] = t->spec;
            } else
                spec.drive = std::get<DrivetrainSpec>(a);
            validate(spec);
            v.spec = spec;
            v.updateReach();
        }
        return CommandStatus::applied;
    }
};
VehicleSystem::VehicleSystem(rigid::World &world) : impl_(std::make_unique<Impl>(world)) {}
VehicleSystem::~VehicleSystem() = default;
VehicleHandle VehicleSystem::spawn(const Spawn &spawn) {
    auto &x = *impl_;
    const auto &s = spawn.spec;
    validate(s);
    auto body = x.world.create(
        {spawn.id,
         {{rigid::Box{s.half}, {}, {1, 0, 0, 0}, s.mass / (8 * s.half.x * s.half.y * s.half.z)}},
         spawn.pose,
         spawn.velocity,
         {},
         rigid::Motion::dynamic,
         {},
         {.55f, .34f, .23f},
         true,
         false},
        s.com);
    Vehicle v{s, body, x.world.inverseInertia(body)};
    v.updateReach();
    auto &snap = v.current;
    snap.pose = spawn.pose;
    snap.velocity = spawn.velocity;
    snap.count = s.count;
    snap.driveType = s.drive.type;
    snap.rpm = s.drive.idle;
    const float speed = (glm::conjugate(spawn.pose.rotation) * spawn.velocity).x;
    for (unsigned i = 0; i < s.count; ++i)
        snap.wheels[i].omega = speed / s.wheels[i].radius;
    v.previous = snap;
    try {
        if (s.cabin) {
            v.cabin = std::make_unique<detail::Cabin>(*s.cabin);
            detail::updateGrid(v.current);
            v.previous = v.current;
        }
        return x.vehicles.emplace(std::move(v));
    } catch (...) {
        x.world.destroy(body);
        throw;
    }
}
CommandStatus VehicleSystem::setInput(VehicleHandle h, VehicleInput input) {
    auto *v = impl_->vehicles.get(h);
    if (!v)
        return CommandStatus::staleHandle;
    v->latched = controls(input);
    return CommandStatus::applied;
}
void VehicleSystem::consume(VehicleCommandBuffer &buffer) {
    auto &x = *impl_;
    for (auto &c : buffer.commands()) {
        if (c.status != CommandStatus::queued)
            continue;
        if (auto *s = std::get_if<Spawn>(&c.action)) {
            if (x.world.snapshot().bodies.size() == x.world.capacity())
                c.status = CommandStatus::capacity;
            else {
                c.target = spawn(*s);
                c.status = CommandStatus::applied;
            }
        } else if (auto *v = x.vehicles.get(c.target))
            c.status = x.dispatch(c.target, *v, c.action);
        else
            c.status = CommandStatus::staleHandle;
    }
}
void VehicleSystem::hooks(VehicleHooks callbacks) {
    impl_->hooks = callbacks;
}
void VehicleSystem::pedestrians(std::span<const CharacterCoupling> nearby) {
    impl_->nearby = nearby;
}
std::span<const VehicleEvent> VehicleSystem::events() const {
    return impl_->events;
}
RightingStatus VehicleSystem::rightingStatus(VehicleHandle h) const {
    const auto &v = impl_->get(h);
    if (v.rightingRequested || v.current.rightingActive) {
        if (impl_->waiting)
            return RightingStatus::waitingForCoverage;
        if (v.rightingRequested)
            return RightingStatus::queued;
    }
    return v.current.righting;
}
BoardStatus VehicleSystem::board(VehicleHandle h, unsigned seat, CharacterCoupling &person,
                                 const rigid::StaticView &view, const rigid::Gravity &gravity) {
    auto &x = *impl_;
    auto *v = x.vehicles.get(h);
    if (!v)
        return BoardStatus::staleHandle;
    if (seat >= v->spec.seatCount)
        return BoardStatus::invalidSeat;
    if (v->passengers.links[seat].rider)
        return BoardStatus::seatOccupied;
    if (person.inGrid() || person.seated() || x.busy(person.id()) || v->current.overturned)
        return BoardStatus::busy;
    if (x.hooks.canEnter && !x.hooks.canEnter(x.hooks.context, h, person.id(), seat))
        return BoardStatus::policyDenied;
    return detail::board(*v, seat, person, {view, x.world, gravity, x.nearby});
}
DisembarkStatus VehicleSystem::exit(VehicleHandle h, unsigned seat, const rigid::StaticView &view,
                                    const rigid::Gravity &gravity) {
    auto &x = *impl_;
    auto *v = x.vehicles.get(h);
    if (!v)
        return DisembarkStatus::staleHandle;
    if (seat >= v->spec.seatCount)
        return DisembarkStatus::invalidSeat;
    auto &link = v->passengers.links[seat];
    if (link.phase != OccupantState::Seated)
        return DisembarkStatus::notSeated;
    if (x.hooks.canExit && !x.hooks.canExit(x.hooks.context, h, link.rider->id(), seat))
        return DisembarkStatus::policyDenied;
    return detail::exit(*v, seat, {view, x.world, gravity, x.nearby});
}
CommandStatus VehicleSystem::drive(VehicleHandle h, BodyId driver, VehicleInput input) {
    auto *v = impl_->vehicles.get(h);
    if (!v)
        return CommandStatus::staleHandle;
    const auto &link = v->passengers.links.front();
    if (link.phase != OccupantState::Seated || link.rider->id() != driver)
        return CommandStatus::notDriver;
    v->latched = controls(input);
    return CommandStatus::applied;
}
CabinStatus VehicleSystem::enterCabin(VehicleHandle h, CharacterCoupling &c) {
    auto *v = impl_->vehicles.get(h);
    if (!v)
        return CabinStatus::staleHandle;
    if (!v->cabin)
        return CabinStatus::noCabin;
    if (c.inGrid() || c.seated() || impl_->busy(c.id()))
        return CabinStatus::busy;
    if (c.fixedDelta() != float(impl_->world.schedule().fixedDelta))
        throw std::invalid_argument("different cabin clocks");
    return v->cabin->enter(c, *v->current.grid);
}
CabinStatus VehicleSystem::transferFromCabin(VehicleHandle h, CharacterCoupling &c) {
    auto *v = impl_->vehicles.get(h);
    if (!v)
        return CabinStatus::staleHandle;
    if (!v->cabin)
        return CabinStatus::noCabin;
    return v->cabin->leave(c, *v->current.grid, impl_->world, nullptr);
}
CabinStatus VehicleSystem::leaveCabin(VehicleHandle h, CharacterCoupling &c,
                                      const rigid::StaticView &view) {
    auto *v = impl_->vehicles.get(h);
    if (!v)
        return CabinStatus::staleHandle;
    if (!v->cabin)
        return CabinStatus::noCabin;
    return v->cabin->leave(c, *v->current.grid, impl_->world, &view);
}
CabinStatus VehicleSystem::walkCabin(VehicleHandle h, CharacterCoupling &c, LocomotionInput input) {
    auto *v = impl_->vehicles.get(h);
    if (!v)
        return CabinStatus::staleHandle;
    if (!v->cabin)
        return CabinStatus::noCabin;
    return v->cabin->input(c, input);
}

CommandStatus VehicleSystem::push(const PushRequest &request) {
    auto &x = *impl_;
    const auto *body = x.world.state(request.target);
    if (!body)
        return CommandStatus::staleHandle;
    CommandStatus status = CommandStatus::notVehicle;
    x.vehicles.each([&](VehicleHandle, Vehicle &v) {
        if (v.body != request.target)
            return;
        if (!finite(request.impulse) || !finite(request.point))
            throw std::invalid_argument("invalid push");
        // A character has its own aggregate push budget. Also bound the
        // vehicle response to callers with a higher character force budget.
        const double size = glm::length(glm::dvec3(request.impulse));
        const double limit = 1200. * x.world.schedule().fixedDelta - v.pushUsed;
        v.pushUsed += std::min(limit, size);
        const auto impulse = size > limit ? request.impulse * float(limit / size) : request.impulse;
        v.pushes.force += impulse;
        v.pushes.torque += glm::cross(glm::vec3(request.point - body->current.center), impulse);
        status = CommandStatus::applied;
    });
    return status;
}
CoupledResult VehicleSystem::walkOutside(CharacterCoupling &person, const rigid::StaticView &view,
                                         const rigid::Gravity &gravity, const LocomotionEnvironment &env,
                                         LocomotionInput input) {
    auto &leaves = impl_->leaves;
    leaves.clear();
    impl_->vehicles.each([&](VehicleHandle, Vehicle &v) {
        for (unsigned i = 0; i < v.spec.doorCount; ++i)
            if (v.current.doors[i])
                leaves.push_back(detail::leaf(v, i));
    });
    auto result = person.step(view, impl_->world, gravity, env, input, {}, leaves);
    for (auto &request : result.pushes)
        push(request);
    return result;
}
void VehicleSystem::attach(ForceModule m) {
    if (!m.evaluate)
        throw std::invalid_argument("missing force evaluator");
    impl_->modules.push_back(m);
}
const VehicleSnapshot &VehicleSystem::current(VehicleHandle h) const {
    return impl_->get(h).current;
}
const VehicleSnapshot &VehicleSystem::previous(VehicleHandle h) const {
    return impl_->get(h).previous;
}
rigid::BodyHandle VehicleSystem::chassis(VehicleHandle h) const {
    return impl_->get(h).body;
}

StepStatus VehicleSystem::step(const rigid::Gravity &gravity, const rigid::StaticView &view,
                               RoadWeather weather) {
    return advance(gravity, view, weather, nullptr);
}
StepStatus VehicleSystem::step(const rigid::Gravity &gravity, const rigid::StaticView &view,
                               RoadWeather weather, const WaterQuery &water) {
    if (!water)
        throw std::invalid_argument("empty water callback");
    return advance(gravity, view, weather, &water);
}
StepStatus VehicleSystem::advance(const rigid::Gravity &gravity, const rigid::StaticView &view,
                                  RoadWeather weather, const WaterQuery *water) {
    auto &x = *impl_;
    const auto schedule = x.world.schedule();
    const float dt = float(schedule.fixedDelta);
    if (schedule.substeps != 1 || schedule.fixedDelta > 1. / 60. + 1.e-9)
        throw std::invalid_argument("vehicle step requires one tick <= 1/60s");
    auto fraction = [](float a) { return a >= 0 && a <= 1; };
    if (!finite(weather.wind) || !fraction(weather.glaze) || !fraction(weather.wetness) ||
        !fraction(weather.snow))
        throw std::invalid_argument("invalid road weather");
    if (x.limit() > x.events.capacity() || !x.world.impactCapacity())
        throw std::logic_error("changed impact budget while vehicle system is attached");
    x.events.clear();
    x.motions.clear();
    auto status = StepStatus::advanced;
    x.vehicles.each([&](VehicleHandle h, Vehicle &v) {
        if (status != StepStatus::advanced)
            return;
        const auto *body = x.world.state(v.body);
        assert(body); // membership is owned by this system
        v.input =
            x.hooks.modifyInput ? controls(x.hooks.modifyInput(x.hooks.context, h, v.latched)) : v.latched;
        v.trial = v.current;
        Wrench external;
        for (auto module : x.modules) {
            auto a = module.evaluate(module.context, h, v.current, dt);
            if (!finite(a.force) || !finite(a.torque))
                throw std::invalid_argument("non-finite module wrench");
            external.force += a.force;
            external.torque += a.torque;
        }
        const auto g = gravity.at(body->current.center, body->velocity);
        if (detail::righting(v, *body, view, x.world, g, external, schedule.fixedDelta) ==
                Coverage::pending ||
            detail::doors(v, {view, x.world, gravity, x.nearby}, schedule.fixedDelta) ==
                Coverage::pending ||
            (v.cabin && v.cabin->occupied() && v.cabin->trial(*v.current.grid, g) == Coverage::pending)) {
            status = StepStatus::waitingForCoverage;
            return;
        }
        if (v.trial.rightingActive)
            v.input = {};
        v.trial.controls = v.input;
        v.trial.driveType = v.spec.drive.type;
        v.trial.powerKW = 0;
        v.trial.signalSeconds =
            v.input.indicator != TurnSignal::off && v.current.controls.indicator == v.input.indicator
                ? std::fmod(v.current.signalSeconds + schedule.fixedDelta, .8)
                : 0.;
        auto motion = detail::solve(v, *body, view, g, weather, external, schedule.fixedDelta, water,
                                    x.world.revision());
        if (motion)
            x.motions.push_back(*motion);
        else
            status = StepStatus::waitingForCoverage;
    });
    if (status == StepStatus::advanced)
        status = x.world.step(gravity, view, x.motions).status;
    else
        x.world.freeze();
    x.waiting = status == StepStatus::waitingForCoverage;
    if (status != StepStatus::advanced) {
        x.collapse();
        return status;
    }
    x.vehicles.each([&](VehicleHandle h, Vehicle &v) {
        const auto &state = *x.world.state(v.body);
        v.previous = v.current;
        v.current = v.trial;
        v.current.pose = state.current;
        v.current.velocity = state.velocity;
        v.current.spin = state.spin;
        if (v.cabin) {
            v.current.acceleration = glm::dvec3(state.velocity - v.previous.velocity) / schedule.fixedDelta;
            v.current.angularAcceleration = glm::dvec3(state.spin - v.previous.spin) / schedule.fixedDelta;
            detail::updateGrid(v.current);
            v.cabin->commit();
        }
        detail::publishSeats(v, h, x.events, {view, x.world, gravity, x.nearby});
        if (v.current.overturned != v.previous.overturned)
            x.events.emplace_back(RolloverEvent{h, v.current.overturned});
        x.collisions(h, v);
        v.rightingRequested = false;
        v.pending = {};
        v.pushes = {};
        v.pushUsed = 0;
        v.restartRequested = false;
        v.shiftDelay = v.nextDelay;
    });
    return status;
}
VehicleSnapshot interpolate(const VehicleSnapshot &a, const VehicleSnapshot &b, double alpha) {
    if (!(alpha >= 0 && alpha <= 1) || a.count != b.count)
        throw std::invalid_argument("invalid vehicle sample");
    assert(a.count <= maxWheels);
    if (alpha == 0)
        return a;
    if (alpha == 1)
        return b;
    auto out = b;
    const float u = float(alpha);
    out.pose.center = a.pose.center + (b.pose.center - a.pose.center) * alpha;
    if (a.pose.rotation != b.pose.rotation)
        out.pose.rotation = glm::slerp(a.pose.rotation, b.pose.rotation, u);
    out.velocity = a.velocity + (b.velocity - a.velocity) * u;
    out.spin = a.spin + (b.spin - a.spin) * u;
    out.rpm = std::lerp(a.rpm, b.rpm, u);
    out.powerKW = std::lerp(a.powerKW, b.powerKW, u);
    for (unsigned i = 0; i < maxDoors; ++i)
        out.doors[i] = std::lerp(a.doors[i], b.doors[i], u);
    if (b.grid) {
        out.acceleration = a.acceleration + (b.acceleration - a.acceleration) * alpha;
        out.angularAcceleration =
            a.angularAcceleration + (b.angularAcceleration - a.angularAcceleration) * alpha;
        detail::updateGrid(out);
    }
    out.submergence = std::lerp(a.submergence, b.submergence, u);
    out.intakeDepth = std::lerp(a.intakeDepth, b.intakeDepth, u);
    out.waterDepth = std::lerp(a.waterDepth, b.waterDepth, u);
    out.exposure = std::lerp(a.exposure, b.exposure, alpha);
    out.thrust = std::lerp(a.thrust, b.thrust, u);
    for (unsigned i = 0; i < b.count; ++i) {
        const auto &l = a.wheels[i], &r = b.wheels[i];
        auto &w = out.wheels[i];
        w.roll = std::lerp(l.roll, r.roll, u);
        w.steer = std::lerp(l.steer, r.steer, u);
        w.omega = std::lerp(l.omega, r.omega, u);
        w.compression = std::lerp(l.compression, r.compression, u);
        w.slip = std::lerp(l.slip, r.slip, u);
        w.slipAngle = std::lerp(l.slipAngle, r.slipAngle, u);
        w.load = std::lerp(l.load, r.load, u);
        w.friction = std::lerp(l.friction, r.friction, u);
        w.waterDepth = std::lerp(l.waterDepth, r.waterDepth, u);
    }
    return out;
}
} // namespace omg::physics::vehicle
