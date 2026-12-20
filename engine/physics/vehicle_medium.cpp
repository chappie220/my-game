#include "engine/physics/vehicle_tire.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace omg::physics::vehicle::detail {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
struct Displacement {
    double fraction, centroid;
};

// Exact spherical cap integral. Centroid is signed along local up.
Displacement cap(double depth, double radius) {
    const double u = std::min(1., depth / (2. * radius));
    return {u * u * (3. - 2. * u), -3. * radius * (1. - u) * (1. - u) / (3. - 2. * u)};
}
// Circular segment of an upright tire cylinder.
Displacement tire(double depth, double radius) {
    const double x = 1. - std::min(2., depth / radius);
    const double y = std::sqrt(1. - x * x);
    const double area = std::acos(x) - x * y;
    if (area == 0)
        return {0, -radius}; // tangent
    return {area / std::numbers::pi, -2. * radius * y * y * y / (3. * area)};
}

struct Fluid {
    const rigid::State &body;
    glm::dmat3 axes;
    D up;
    D force{}, torque{};
    double submerged{}, volume{};
    D relative(D arm, const Submerged &sample) const {
        return D(body.velocity) + glm::cross(D(body.spin), arm) - D(sample.flow);
    }
    void apply(D arm, D f) {
        force += f;
        torque += glm::cross(arm, f);
    }
    void immerse(D center, Displacement cell, double volumeM3, const Submerged &sample, D area, D gravity,
                 const BuoyancySpec &spec, double dt, double mass) {
        const double displaced = volumeM3 * cell.fraction;
        const D arm = center + up * cell.centroid;
        const double wetMass = displaced * sample.density;
        const D flow = relative(arm, sample);
        const D v = glm::transpose(axes) * flow;
        // Backward linearisation of quadratic drag. Each volume's share
        // of the mass limits drag to a dissipative impulse at high speed.
        D k = .5 * double(sample.density) * area * glm::abs(v);
        // Linear sway resistance at low cross-flow couples hull heading
        // to the water-relative course even as quadratic drag fades.
        k.y += spec.swayDamping * wetMass;
        const D drag = -k * v / (1. + dt * k / (mass * volumeM3 / volume));
        const double vertical = spec.heaveDamping * wetMass * glm::dot(flow, up) /
                                (1. + dt * spec.heaveDamping * sample.density * volume / mass);
        apply(arm, -gravity * wetMass + axes * drag - up * vertical);
        submerged += displaced;
    }
};
double tireVolume(const WheelSpec &w) {
    return std::numbers::pi * w.radius * w.radius * w.width;
}
} // namespace

void ignition(Vehicle &v, double dt) {
    auto &out = v.trial;
    const auto &spec = v.spec.buoyancy;
    const bool submerged = out.intakeDepth > spec.floodDepth;
    out.exposure = submerged ? out.exposure + dt : 0.f;
    // Accumulate in simulation time. Round only at comparison to the
    // precision of the authored threshold, including exact tick multiples.
    if (submerged && float(out.exposure) >= spec.floodSeconds)
        out.fault = v.spec.drive.type == Drive::electric ? EngineFault::isolated : EngineFault::flooded;
    if (v.restartRequested) {
        if (out.intakeDepth > 0)
            out.restart = RestartResult::submerged;
        else {
            out.fault = EngineFault::none;
            out.restart = RestartResult::restarted;
        }
    }
}

Coverage fluid(Vehicle &v, const rigid::State &body, const WaterQuery &water, std::uint64_t tick, V gravity,
               Wrench &external, double dt, DriveSplit &drive) {
    auto &out = v.trial;
    const auto &s = v.spec;
    const auto &b = s.buoyancy;
    const auto &pose = body.current;
    const auto axes = glm::mat3_cast(glm::normalize(glm::dquat(pose.rotation)));
    if (gravity == V(0))
        throw std::domain_error("water sampling requires gravity");
    const D up = -glm::normalize(D(gravity));
    Fluid f{body, axes, up};
    auto arm = [&](V local) { return axes * D(local - s.com); };
    auto sample = [&](D r) {
        auto result = queryWater(water, pose.center + r, V(up), tick);
        if (auto *wet = std::get_if<Submerged>(&result))
            out.waterDepth = std::max(out.waterDepth, wet->depth);
        return result;
    };
    auto intake = sample(arm(b.intakePoint));
    if (std::holds_alternative<Pending>(intake))
        return Coverage::pending;
    if (auto *wet = std::get_if<Submerged>(&intake))
        out.intakeDepth = wet->depth;
    ignition(v, dt);
    double hull = 0;
    for (unsigned i = 0; i < b.count; ++i)
        hull += b.cells[i].volume;
    f.volume = hull;
    for (unsigned i = 0; i < s.count; ++i)
        f.volume += tireVolume(s.wheels[i]);
    for (unsigned i = 0; i < b.count; ++i) {
        const auto &cell = b.cells[i];
        const D center = arm(cell.center);
        const auto column = sample(center - up * double(cell.radius));
        if (std::holds_alternative<Pending>(column))
            return Coverage::pending;
        if (auto *wet = std::get_if<Submerged>(&column)) {
            const auto cut = cap(wet->depth, cell.radius);
            f.immerse(center, cut, cell.volume, *wet, D(b.dragArea) * (cell.volume / hull * cut.fraction),
                      D(gravity), b, dt, s.mass);
        }
    }
    for (unsigned i = 0; i < s.count; ++i) {
        const auto &w = s.wheels[i];
        auto &wheel = out.wheels[i];
        const D center = arm(w.mount + w.axis * (w.travel - wheel.compression));
        const auto column = sample(center - up * double(w.radius));
        if (std::holds_alternative<Pending>(column))
            return Coverage::pending;
        if (auto *wet = std::get_if<Submerged>(&column)) {
            wheel.waterDepth = wet->depth;
            const double h = std::min(2. * w.radius, double(wet->depth));
            const D area = D(w.width, 2. * w.radius, w.width) * (b.wheelDrag * h);
            f.immerse(center, tire(h, w.radius), tireVolume(w), *wet, area, D(gravity), b, dt, s.mass);
        }
    }
    out.submergence = float(f.submerged / f.volume);
    if (s.marine) {
        const auto &pump = *s.marine;
        const D r = arm(pump.point);
        const auto column = sample(r - up * double(pump.radius));
        if (std::holds_alternative<Pending>(column))
            return Coverage::pending;
        if (auto *wet = std::get_if<Submerged>(&column)) {
            const double feed = tire(wet->depth, pump.radius).fraction;
            const double angle = pump.steerAngle * v.input.steer;
            const double direction = v.input.reverse ? -pump.reverseFraction : 1.;
            drive.pumpFraction = feed * (drive.onRoad ? std::min(1., 2. * out.submergence) : 1.);
            const double demand = out.fault == EngineFault::none && !v.input.brake && !drive.brakeForShift
                                      ? v.input.throttle
                                      : 0.;
            out.thrust = float(direction * drive.pumpFraction * pump.thrust * demand);
            const D nozzle = axes * D(std::cos(angle), -std::sin(angle), 0);
            const D blade = axes * D(std::sin(angle), std::cos(angle), 0);
            const double side = glm::dot(blade, f.relative(r, *wet));
            const double rudder = -.5 * wet->density * pump.rudderArea * feed * side * std::abs(side);
            f.apply(r, nozzle * double(out.thrust) + blade * rudder);
        }
    }
    const D rate = D(b.angularDamping) * double(out.submergence);
    const D omega = glm::transpose(axes) * D(body.spin);
    f.torque -= axes * (glm::inverse(glm::dmat3(v.inverse)) * (omega * rate / (1. + double(dt) * rate)));
    external.force += V(f.force);
    external.torque += V(f.torque);
    return Coverage::ready;
}
} // namespace omg::physics::vehicle::detail
