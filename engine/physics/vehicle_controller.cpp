#include "engine/physics/vehicle_tire.hpp"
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
    explicit Impl(rigid::World &w) : world(w) { motions.reserve(w.capacity()); }
    ~Impl() {
        vehicles.each([&](VehicleHandle, Vehicle &v) { world.destroy(v.body); });
    }
    const Vehicle &get(VehicleHandle h) const {
        if (auto *v = vehicles.get(h))
            return *v;
        throw std::invalid_argument("stale vehicle read");
    }
    void collapse() {
        vehicles.each([](VehicleHandle, Vehicle &v) { v.previous = v.current; });
    }
    CommandStatus dispatch(VehicleHandle h, Vehicle &v, Action &a) {
        if (std::holds_alternative<Destroy>(a)) {
            world.destroy(v.body);
            if (!vehicles.erase(h))
                throw std::logic_error("vehicle handle invalidated during dispatch");
        } else if (auto *i = std::get_if<VehicleInput>(&a))
            v.input = controls(*i);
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
    snap.rpm = s.drive.idle;
    const float speed = (glm::conjugate(spawn.pose.rotation) * spawn.velocity).x;
    for (unsigned i = 0; i < s.count; ++i)
        snap.wheels[i].omega = speed / s.wheels[i].radius;
    v.previous = snap;
    try {
        return x.vehicles.emplace(v);
    } catch (...) {
        x.world.destroy(body);
        throw;
    }
}
CommandStatus VehicleSystem::setInput(VehicleHandle h, VehicleInput input) {
    auto *v = impl_->vehicles.get(h);
    if (!v)
        return CommandStatus::staleHandle;
    v->input = controls(input);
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
    x.motions.clear();
    auto status = StepStatus::advanced;
    x.vehicles.each([&](VehicleHandle h, Vehicle &v) {
        if (status != StepStatus::advanced)
            return;
        const auto *body = x.world.state(v.body);
        assert(body); // membership is owned by this system
        Wrench external;
        for (auto module : x.modules) {
            auto a = module.evaluate(module.context, h, v.current, dt);
            if (!finite(a.force) || !finite(a.torque))
                throw std::invalid_argument("non-finite module wrench");
            external.force += a.force;
            external.torque += a.torque;
        }
        const auto g = gravity.at(body->current.center, body->velocity);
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
    if (status != StepStatus::advanced) {
        x.collapse();
        return status;
    }
    x.vehicles.each([&](VehicleHandle, Vehicle &v) {
        const auto &state = *x.world.state(v.body);
        v.previous = v.current;
        v.current = v.trial;
        v.current.pose = state.current;
        v.current.velocity = state.velocity;
        v.current.spin = state.spin;
        v.pending = {};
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
