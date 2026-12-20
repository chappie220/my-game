#include "engine/physics/vehicle_spec.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace omg::physics::vehicle {
namespace {
bool finite(glm::vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
bool positive(float x) {
    return x > 0 && std::isfinite(x);
}
bool nonnegative(float x) {
    return x >= 0 && std::isfinite(x);
}
bool unit(glm::vec3 x) {
    return std::abs(glm::length(x) - 1) < 1e-5f;
}
void cabin(VehicleSpec &s, unsigned rows) {
    s.seatCount = s.doorCount = 2 * rows;
    for (unsigned i = 0; i < s.seatCount; ++i) {
        float y = (i % 2 ? -.46f : .46f), x = .48f - 1.08f * (i / 2);
        s.seats[i] = {{x, y, .04f}, i};
        s.doors[i] = {{x + .44f, std::copysign(s.half.y, y), 0}, {0, 0, 1}, -std::copysign(1.18f, y)};
    }
    s.sockets = {{{Socket::cockpit, {.47f, .46f, .42f}},
                  {Socket::chase, {-s.half.x, 0, .48f}},
                  {Socket::cargo, {-s.half.x + .44f, 0, .07f}}}};
}
} // namespace
void validate(const VehicleSpec &s) {
    if (!positive(s.mass) || !finite(s.half) || !finite(s.com) ||
        glm::any(glm::greaterThanEqual(glm::abs(s.com), s.half)) || !nonnegative(s.aero.cdA) ||
        !nonnegative(s.aero.downforce) || !nonnegative(s.aero.sideArea) || !positive(s.steerRate) ||
        !positive(s.returnRate) || !positive(s.steerSpeed) || s.count < 2 || s.count > maxWheels ||
        s.count % 2)
        throw std::invalid_argument("invalid chassis");
    bool driven = false;
    for (unsigned i = 0; i < s.count; ++i) {
        const auto &w = s.wheels[i];
        if (!finite(w.mount) || !unit(w.axis) || w.axis.z > -.5f || !positive(w.radius) ||
            !positive(w.width) || !positive(w.travel) ||
            !(w.staticLength > 0 && w.staticLength < w.travel) || !positive(w.spring) ||
            !nonnegative(w.compression) || !nonnegative(w.rebound) || !nonnegative(w.antiRoll) ||
            !positive(w.inertia) || !positive(w.brakeTorque) || !(w.maxSteer >= 0 && w.maxSteer < 1.5f) ||
            (w.steering && !w.maxSteer) || w.mount.z + w.staticLength * w.axis.z - w.radius >= -s.half.z ||
            ((i % 2) && w.mount.y >= s.wheels[i - 1].mount.y))
            throw std::invalid_argument("invalid wheel or clearance");
        driven |= w.driven;
    }
    const auto &d = s.drive;
    if (!driven || !positive(d.redline) || !nonnegative(d.idle) || !positive(d.finalDrive) ||
        !positive(d.reverse) || !nonnegative(d.regen) || !nonnegative(d.downshift) ||
        !nonnegative(d.upshift) || d.gears < 1 || d.gears > d.ratios.size() || d.keys < 2 ||
        d.keys > d.curve.size() || d.curve[0].rpm != 0 || d.curve[d.keys - 1].rpm != d.redline ||
        (d.type == Drive::electric && (d.gears != 1 || d.idle != 0)) ||
        (d.type == Drive::combustion &&
         !(0 < d.idle && d.idle < d.downshift && d.downshift < d.upshift && d.upshift < d.redline)))
        throw std::invalid_argument("invalid drivetrain");
    for (unsigned i = 0; i < d.gears; ++i)
        if (!positive(d.ratios[i]) || (i && !(d.ratios[i] < d.ratios[i - 1] &&
                                              d.downshift * d.ratios[i - 1] < d.upshift * d.ratios[i])))
            throw std::invalid_argument("gear ratio or shift overlap");
    for (unsigned i = 0; i < d.keys; ++i)
        if (!nonnegative(d.curve[i].nm) || (i && !(d.curve[i].rpm > d.curve[i - 1].rpm)))
            throw std::invalid_argument("invalid torque curve");
    if (s.seatCount > s.seats.size() || s.doorCount > s.doors.size())
        throw std::invalid_argument("invalid cabin");
    for (unsigned i = 0; i < s.seatCount; ++i)
        if (!finite(s.seats[i].position) || s.seats[i].door >= s.doorCount)
            throw std::invalid_argument("invalid seat");
    for (unsigned i = 0; i < s.doorCount; ++i) {
        auto &door = s.doors[i];
        if (!finite(door.hinge) || !unit(door.axis) ||
            !(std::abs(door.angle) > 0 && std::abs(door.angle) <= 3.142f))
            throw std::invalid_argument("invalid hinge");
    }
    for (auto &p : s.sockets)
        if (!finite(p.position))
            throw std::invalid_argument("invalid socket");
}

VehicleSpec electricSedan() {
    VehicleSpec s;
    for (unsigned i = 0; i < 4; ++i) {
        auto &w = s.wheels[i];
        w.mount = {i < 2 ? 1.36f : -1.36f, i % 2 ? -.79f : .79f, -.255f};
        w.steering = i < 2;
        w.parking = i >= 2;
    }
    cabin(s, 2);
    return s;
}
VehicleSpec trailSuv() {
    auto s = electricSedan();
    s.mass = 2150;
    s.half = {2.26f, .96f, .66f};
    s.com.z = -.32f;
    s.aero = {.94f, .05f, 4.5f};
    for (auto &w : s.wheels) {
        w.radius = .395f;
        w.travel = .39f;
        w.staticLength = .235f;
        w.spring = 43000;
        w.mount.z = -.30f;
        w.inertia = 2.3f;
        w.brakeTorque = 3100;
    }
    auto &d = s.drive;
    d.type = Drive::combustion;
    d.idle = 850;
    d.redline = 6500;
    d.upshift = 5100;
    d.downshift = 1900;
    d.gears = 6;
    d.ratios = {4.1f, 2.58f, 1.7f, 1.25f, .97f, .75f};
    d.reverse = 3.9f;
    d.finalDrive = 3.9f;
    d.regen = 0;
    d.curve = {{{0, 180}, {1500, 370}, {3900, 430}, {5800, 320}, {6500, 0}}};
    d.keys = 5;
    cabin(s, 2);
    return s;
}
VehicleSpec utilityTruck() {
    auto s = trailSuv();
    s.mass = 3900;
    s.half = {3.16f, 1.09f, .69f};
    s.count = 6;
    s.aero = {1.62f, 0, 6};
    s.drive.finalDrive = 4.8f;
    for (unsigned i = 0; i < s.count; ++i) {
        auto &w = s.wheels[i];
        if (i >= 4)
            w = s.wheels[i - 2];
        w.mount.x = i < 2 ? 2.22f : (i < 4 ? -.57f : -1.65f);
        w.mount.y = i % 2 ? -.94f : .94f;
        w.spring = 56000;
        w.brakeTorque = 4100;
    }
    cabin(s, 1);
    return s;
}
} // namespace omg::physics::vehicle
