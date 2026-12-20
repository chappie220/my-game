#include "engine/physics/vehicle_tire.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <stdexcept>

namespace omg::physics::vehicle::detail {
using D = glm::dvec3;
using V = glm::vec3;
namespace {
struct Motion {
    D velocity, spin;
    double inverseMass;
    glm::dmat3 inverse;
};
struct Axis {
    D direction, arm;
    double mobility, impulse{};
    Axis() = default;
    Axis(const Motion &m, D offset, D dir)
        : direction(dir), arm(glm::cross(offset, dir)),
          mobility(m.inverseMass + glm::dot(arm, m.inverse * arm)) {}
    double speed(const Motion &m) const { return glm::dot(direction, m.velocity) + glm::dot(arm, m.spin); }
    void apply(Motion &m, double target) {
        const double change = target - impulse;
        m.velocity += direction * (change * m.inverseMass);
        m.spin += m.inverse * (arm * change);
        impulse = target;
    }
};
struct Patch {
    Axis normal, forward, left;
    double springImpulse{}, stopSpeed{}, softness{}, omegaFree{}, brake{}, speed{}, grip{};
    double wheelSpeed(const WheelSpec &w, double traction) const {
        const double momentum = omegaFree * w.inertia - traction * w.radius;
        return (momentum - std::clamp(momentum, -brake, brake)) / w.inertia;
    }
};
float envelope(const DrivetrainSpec &d, float rpm) {
    for (unsigned i = 1; i < d.keys; ++i) {
        const auto a = d.curve[i - 1], b = d.curve[i];
        if (rpm <= b.rpm)
            return std::lerp(a.nm, b.nm, (rpm - a.rpm) / (b.rpm - a.rpm));
    }
    return 0; // redline fuel cut
}
struct Power {
    double torque, regen;
    float brake;
};
Power transmission(Vehicle &v, float dt, double speed, bool braking) {
    auto &s = v.spec;
    auto &out = v.trial;
    const auto &d = s.drive;
    unsigned driven = 0;
    float shaft = 0;
    for (unsigned i = 0; i < s.count; ++i)
        if (s.wheels[i].driven) {
            shaft += out.wheels[i].omega;
            ++driven;
        }
    if (v.input.neutral) {
        out.rpm = out.fault == EngineFault::none ? d.idle : 0;
        out.reverseLights = false;
        out.brakeLights = v.input.brake > 0 || v.input.handbrake;
        v.nextDelay = v.shiftDelay;
        return {0, 0, v.input.brake};
    }
    if (out.fault != EngineFault::none) {
        out.rpm = 0;
        out.brakeLights = v.input.brake > 0 || v.input.handbrake;
        v.nextDelay = v.shiftDelay;
        return {0, 0, v.input.brake};
    }
    shaft /= driven;
    int gear = std::min(out.gear, int(d.gears)); // a gearbox exchange can reduce the number of gears
    const bool changing = v.input.reverse != (gear < 0);
    v.nextDelay = std::max(0.f, v.shiftDelay - dt);
    if (changing && !braking)
        gear = v.input.reverse ? -1 : 1;
    auto ratio = [&] { return (gear < 0 ? -d.reverse : d.ratios[gear - 1]) * d.finalDrive; };
    auto rpm = [&] { return std::max(d.idle, 9.549297f * std::abs(shaft * ratio())); };
    if (d.type == Drive::combustion && gear > 0 && !v.nextDelay) {
        if (rpm() > d.upshift && unsigned(gear) < d.gears)
            ++gear;
        else if (rpm() < d.downshift && gear > 1)
            --gear;
    }
    if (gear != out.gear)
        v.nextDelay = .32f;
    out.gear = gear;
    out.rpm = rpm();
    out.reverseLights = gear < 0;
    const float brake = braking ? 1.f : v.input.brake;
    const float pedal = brake > 0 ? 0 : v.input.throttle;
    // Blend regenerative braking out before static contact. A motor cannot
    // recover energy at standstill or act as a parking brake.
    const double regen = d.type == Drive::electric ? d.regen * std::abs(ratio()) * (1 - pedal) *
                                                         std::tanh(std::max(0., std::abs(speed) - .6) / 3.)
                                                   : 0.;
    out.brakeLights = brake > 0 || regen > 100 || v.input.handbrake;
    return {pedal * envelope(d, out.rpm) * ratio() / driven, regen / driven, brake};
}
// Solve the fully sticking active set, J^T lambda = -momentum. A brake can
// lock longitudinal motion; a free wheel must instead exchange exactly its
// spin momentum. Use the minimum change from the spring preload, subject
// to the friction disks, seal forces and brake capacities. No velocity cutoff.
bool staticSupport(const Motion &m, std::span<Patch> patches, const VehicleSpec &s, double dt) {
    glm::dmat3 a(0), b(0), c(0);
    auto add = [&](const Axis &axis) {
        a += glm::outerProduct(axis.direction, axis.direction);
        b += glm::outerProduct(axis.direction, axis.arm);
        c += glm::outerProduct(axis.arm, axis.arm);
    };
    const D linear = m.velocity / m.inverseMass, angular = glm::inverse(m.inverse) * m.spin;
    D f = -linear, t = -angular;
    std::array<double, maxWheels> freeWheel{};
    for (unsigned i = 0; i < s.count; ++i) {
        auto &p = patches[i];
        if (!p.normal.mobility || p.speed > .6 || p.stopSpeed > 0)
            return false;
        add(p.normal);
        add(p.left);
        if (p.brake > 0)
            add(p.forward);
        else
            freeWheel[i] = p.omegaFree * s.wheels[i].inertia / s.wheels[i].radius;
        f -= p.normal.direction * p.springImpulse + p.forward.direction * freeWheel[i];
        t -= p.normal.arm * p.springImpulse + p.forward.arm * freeWheel[i];
    }
    // Rank loss (e.g. only one axle) leaves unconstrained motion.
    if (glm::determinant(a) < 1.e-10)
        return false;
    const auto inv = glm::inverse(a), bt = glm::transpose(b);
    const auto schur = c - bt * inv * b;
    if (glm::determinant(schur) < 1.e-10)
        return false;
    const D w = glm::inverse(schur) * (t - bt * inv * f), u = inv * (f - b * w);
    auto correction = [&](const Axis &q) { return glm::dot(q.direction, u) + glm::dot(q.arm, w); };
    std::array<D, maxWheels> lambda{};
    for (unsigned i = 0; i < s.count; ++i) {
        auto &p = patches[i];
        const auto &wheel = s.wheels[i];
        const double dn = correction(p.normal), n = p.springImpulse + dn;
        const double x = p.brake > 0 ? correction(p.forward) : freeWheel[i], y = correction(p.left);
        if (n <= 0 || std::abs(dn) > dt * 40 || std::hypot(x, y) > p.grip * n ||
            (p.brake > 0 && std::abs(p.omegaFree * wheel.inertia - x * wheel.radius) > p.brake))
            return false;
        lambda[i] = {x, y, n};
    }
    for (unsigned i = 0; i < s.count; ++i) {
        patches[i].normal.impulse = lambda[i].z;
        patches[i].forward.impulse = lambda[i].x;
        patches[i].left.impulse = lambda[i].y;
    }
    // With full rank and a feasible reaction the contact frame owns all
    // six constrained DOFs. World still resolves any impacts.
    return true;
}
double contact(Motion &motion, Patch &p, const WheelSpec &w, double dt) {
    // Backward Euler spring. The damper seal can carry a small static force
    // at zero stroke speed (a set-valued force, not a velocity threshold).
    const double rigid = p.normal.impulse - p.normal.speed(motion) / p.normal.mobility;
    const double excess = rigid - p.springImpulse;
    const double dynamic = excess - std::clamp(excess, -dt * 32, dt * 32);
    // Unilateral bump stop. Predict full compression and recover any
    // initial overtravel by normal impulse, never by moving the chassis.
    const double stop = rigid + p.stopSpeed / p.normal.mobility;
    const double normal =
        std::max({0., stop, rigid - dynamic * p.softness / (p.normal.mobility + p.softness)});
    const double dn = normal - p.normal.impulse;
    p.normal.apply(motion, normal);
    const double limit = p.grip * normal;
    // Brush compliance converts contact speed to slip. Static friction is
    // the zero-compliance limit. Solve the brake's sticking/sliding branches
    // together with wheel inertia so a full brake cannot reverse the wheel.
    const double rolling = std::max(0., p.speed - .6);
    const double scale = rolling / std::max(normal, 1.e-6);
    double x = p.forward.impulse, y = p.left.impulse;
    const double a = p.forward.mobility + scale / 13.;
    const double b = p.forward.speed(motion) - x * p.forward.mobility;
    const double locked = -b / a;
    x = locked + p.wheelSpeed(w, locked) * w.radius / (a + w.radius * w.radius / w.inertia);
    const double skid =
        std::abs(p.wheelSpeed(w, x) * w.radius - p.forward.speed(motion)) / std::max(1., p.speed);
    const double lateral = scale * (1. + 12. * skid * skid) / 10.;
    y -= (p.left.speed(motion) + lateral * y) / (p.left.mobility + lateral);
    const double length = std::sqrt(x * x + y * y);
    if (length > limit) {
        x *= limit / length;
        y *= limit / length;
    }
    const double dx = x - p.forward.impulse, dy = y - p.left.impulse;
    p.forward.apply(motion, x);
    p.left.apply(motion, y);
    return dn * dn + dx * dx + dy * dy;
}
} // namespace
void Vehicle::updateReach() {
    reach = glm::length(spec.half + glm::abs(spec.com));
    for (unsigned i = 0; i < spec.count; ++i) {
        const auto &w = spec.wheels[i];
        reach = std::max(reach, glm::length(w.mount - spec.com) + w.travel + w.radius);
    }
}
std::optional<rigid::World::TrialMotion> solve(Vehicle &v, const rigid::State &body,
                                               const rigid::StaticView &view, V gravity,
                                               RoadWeather weather, Wrench extra, double fixedDelta,
                                               const WaterQuery *water, std::uint64_t tick) {
    const auto &s = v.spec;
    const float dt = float(fixedDelta);
    const auto &pose = body.current;
    const glm::dmat3 axes = glm::mat3_cast(glm::normalize(glm::dquat(pose.rotation)));
    const auto inv = axes * glm::dmat3(v.inverse) * glm::transpose(axes);
    const D air = D(body.velocity) - D(weather.wind);
    const double x = glm::dot(air, axes[0]), y = glm::dot(air, axes[1]);
    const D drag =
        -.6125 * (axes[0] * (s.aero.cdA * x * std::abs(x)) + axes[1] * (s.aero.sideArea * y * std::abs(y)) +
                  axes[2] * (s.aero.downforce * x * x));
    Motion m{D(body.velocity) +
                 (D(v.pending.force) + D(v.pushes.force) + (D(extra.force) + drag) * double(dt)) /
                     double(s.mass),
             D(body.spin) + inv * (D(v.pending.torque) + D(v.pushes.torque) + D(extra.torque) * double(dt)),
             1. / s.mass, inv};
    m.velocity += D(gravity * dt);
    const auto sweep = Sweep{pose.center, pose.center + double(dt) * m.velocity, v.reach};
    if (view.coverage(sweep) == Coverage::pending)
        return {};
    auto &out = v.trial;
    out.waterDepth = out.intakeDepth = out.submergence = out.thrust = 0;
    out.restart = RestartResult::none;
    // Use this tick's actual suspension stroke for both displaced volume
    // and tire response, including the first tick after a wheel edit.
    std::array<std::optional<rigid::Hit>, maxWheels> hits;
    bool grounded = false;
    for (unsigned i = 0; i < s.count; ++i) {
        const auto &w = s.wheels[i];
        auto &wheel = out.wheels[i];
        const D axis = axes * D(w.axis);
        const auto ray =
            rigid::WorldRay{pose.center + axes * D(w.mount - s.com), axis, double(w.travel) + w.radius};
        auto result = rigid::cast(view, ray);
        if (std::holds_alternative<rigid::Pending>(result))
            return {};
        wheel.compression = 0;
        wheel.waterDepth = 0;
        if (auto *hit = std::get_if<rigid::Hit>(&result);
            hit && glm::dot(hit->normal, axis) < -.25 && glm::dot(hit->normal, axes[2]) > .1) {
            hits[i] = *hit;
            grounded = true;
            wheel.compression = float(w.travel - std::max(0., hit->distance - w.radius));
        }
    }
    const double speed = glm::dot(axes[0], D(body.velocity));
    // A floating jet can reverse against the current. With road contact,
    // brake to a crawl before changing either drive's direction.
    const bool hold = (grounded || !s.marine) && v.input.reverse != (out.gear < 0) && std::abs(speed) > .35;
    DriveSplit drive{grounded, hold};
    if (water) {
        Wrench fluidForce;
        if (fluid(v, body, *water, tick, gravity, fluidForce, fixedDelta, drive) == Coverage::pending)
            return {};
        m.velocity += D(fluidForce.force) * (double(dt) / s.mass);
        m.spin += inv * D(fluidForce.torque) * double(dt);
    } else if (v.restartRequested || v.current.waterDepth > 0)
        ignition(v, fixedDelta);
    if (out.rightingActive) {
        for (unsigned i = 0; i < s.count; ++i) {
            auto &w = out.wheels[i];
            w.contact = WheelContactState::airborne;
            w.load = w.compression = w.slip = w.slipAngle = 0;
        }
        return rigid::World::TrialMotion{v.body, V(m.velocity), V(m.spin)};
    }
    if (!s.count) {
        out.reverseLights = v.input.reverse;
        out.gear = v.input.reverse ? -1 : 1;
        out.brakeLights = v.input.brake > 0;
        out.rpm =
            out.fault == EngineFault::none ? std::lerp(s.drive.idle, s.drive.redline, v.input.throttle) : 0;
        return rigid::World::TrialMotion{v.body, V(m.velocity), V(m.spin)};
    }
    auto power = transmission(v, dt, speed, drive.brakeForShift);
    power.torque *= 1. - drive.pumpFraction;
    const double mu = (1. - .34 * weather.wetness) * (1. - .61 * weather.snow) * (1. - .86 * weather.glaze);
    std::array<Patch, maxWheels> patches{};
    for (unsigned i = 0; i < s.count; ++i) {
        auto &p = patches[i];
        const auto &w = s.wheels[i];
        auto &wheel = out.wheels[i];
        const float target = w.steering ? float(v.input.steer * w.maxSteer * w.steerRatio /
                                                (1 + speed * speed / (s.steerSpeed * s.steerSpeed)))
                                        : 0;
        const float change = dt * (std::abs(target) < std::abs(wheel.steer) ? s.returnRate : s.steerRate);
        wheel.steer += std::clamp(target - wheel.steer, -change, change);
        const D axis = axes * D(w.axis);
        wheel.load = wheel.friction = wheel.slip = wheel.slipAngle = 0;
        wheel.contact = WheelContactState::airborne;
        wheel.absActive = wheel.tcsActive = false;
        double torque = w.driven ? power.torque : 0;
        const bool park = w.parking && v.input.handbrake;
        double braking = park ? w.brakeTorque : power.brake * w.brakeTorque + (w.driven ? power.regen : 0);
        if (const auto &hit = hits[i]) {
            const D r = hit->point - pose.center, n = hit->normal;
            const D heading = axes * D(std::cos(wheel.steer), std::sin(wheel.steer), 0);
            const D side = glm::normalize(glm::cross(n, heading));
            p.normal = {m, r, n};
            p.forward = {m, r, glm::cross(side, n)};
            p.left = {m, r, side};
            const float material = weather.grip ? weather.grip(hit->object, hit->feature) : 1.f;
            if (!(material >= 0 && std::isfinite(material)))
                throw std::invalid_argument("invalid tire grip");
            p.grip = mu * material;
            wheel.friction = float(p.grip);
            wheel.contact = WheelContactState::rolling;
            const double stroke = hit->distance - w.radius;
            const double length = std::max(0., stroke);
            p.stopSpeed = glm::dot(axis, n) * stroke * (stroke < 0 ? .15 : 1.) / dt;
            p.speed = std::abs(p.forward.speed(m));
            const double support = s.mass * 9.81 / s.count + w.spring * (w.staticLength - length);
            const double damper = p.normal.speed(m) < 0 ? w.compression : w.rebound;
            p.springImpulse = dt * support;
            p.softness = 1. / (dt * (damper + w.spring * dt));
            const double traction = p.grip * std::max(0., support) * w.radius;
            // Feed forward available torque and back off on excess measured slip.
            const double slip = v.current.wheels[i].slip;
            const double brakeLimit =
                traction *
                std::clamp(.82 + 1.8 * (std::copysign(1., p.forward.speed(m)) * slip + .1), .0, .82);
            const double driveLimit =
                traction * std::clamp(.92 - 1.8 * (std::copysign(1., torque) * slip - .1), .0, .92);
            if (!park && v.input.abs && p.speed > 1.5 && braking > brakeLimit) {
                braking = brakeLimit;
                wheel.absActive = true;
            }
            if (v.input.tcs && std::abs(torque) > driveLimit) {
                torque = std::copysign(driveLimit, torque);
                wheel.tcsActive = true;
            }
        }
        out.powerKW += float(torque * wheel.omega * .001);
        p.omegaFree = wheel.omega + dt * torque / w.inertia;
        p.brake = dt * braking;
    }
    for (unsigned i = 0; i < s.count; i += 2) {
        const auto &l = s.wheels[i], &r = s.wheels[i + 1];
        const double twist =
            (out.wheels[i].compression - out.wheels[i + 1].compression) * .5 * (l.antiRoll + r.antiRoll);
        patches[i].springImpulse += dt * twist;
        patches[i + 1].springImpulse -= dt * twist;
    }
    if ((v.input.handbrake || power.brake > 0) && staticSupport(m, patches, s, dt)) {
        for (unsigned i = 0; i < s.count; ++i) {
            out.wheels[i].load = float(patches[i].normal.impulse / dt);
            out.wheels[i].omega = 0; // static brake or free rolling on a stationary contact
        }
        return rigid::World::TrialMotion{v.body, {}, {}}; // exact sticking solution
    }
    // Check residual only after a forward/backward pair. Bound the total
    // impulse update relative to one wheel's reference load per tick, well
    // below float precision. Keep the full budget for coupled impacts.
    const double tolerance = 1.e-9 * s.mass * 9.81 * dt / s.count;
    for (unsigned pair = 0; pair < 32; ++pair) {
        double change2 = 0.;
        for (unsigned j = 0; j < 2 * s.count; ++j) {
            const auto i = j < s.count ? j : 2 * s.count - 1 - j;
            if (out.wheels[i].contact != WheelContactState::airborne)
                change2 += contact(m, patches[i], s.wheels[i], dt);
        }
        if (change2 <= tolerance * tolerance)
            break;
    }
    for (unsigned i = 0; i < s.count; ++i) {
        auto &p = patches[i];
        auto &wheel = out.wheels[i];
        const auto &w = s.wheels[i];
        wheel.omega = float(p.wheelSpeed(w, p.forward.impulse));
        wheel.roll += wheel.omega * dt;
        if (wheel.contact == WheelContactState::airborne)
            continue;
        const double vx = p.forward.speed(m);
        wheel.load = float(p.normal.impulse / dt);
        wheel.slip = float((wheel.omega * w.radius - vx) / std::max(1., std::abs(vx)));
        wheel.slipAngle = float(std::atan2(p.left.speed(m), std::max(1., std::abs(vx))));
        if (std::hypot(p.forward.impulse, p.left.impulse) >= .999 * p.normal.impulse * p.grip)
            wheel.contact = WheelContactState::limited;
    }
    return rigid::World::TrialMotion{v.body, V(m.velocity), V(m.spin)};
}
} // namespace omg::physics::vehicle::detail
