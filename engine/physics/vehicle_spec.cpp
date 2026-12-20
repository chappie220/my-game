#include "engine/physics/vehicle_spec.hpp"
#include "engine/physics/vehicle_cabin.hpp"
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
void displacement(VehicleSpec &s, float radius, float volume, float z) {
    auto &b = s.buoyancy;
    b.count = 0;
    for (float x : {-.75f, -.25f, .25f, .75f})
        for (float y : {-.72f, .72f})
            b.cells[b.count++] = {{x * s.half.x, y * s.half.y, z}, radius, volume / 8};
    b.intakePoint = {s.half.x * .85f, 0, .08f};
}
void cabin(VehicleSpec &s, unsigned rows, float hipZ, float eyeZ) {
    s.seatCount = s.doorCount = 2 * rows;
    for (unsigned i = 0; i < s.seatCount; ++i) {
        float y = (i % 2 ? -.46f : .46f), x = .48f - 1.08f * (i / 2);
        s.seats[i] = {{x, y, hipZ}, i};
        s.doors[i] = {{x + .44f, std::copysign(s.half.y, y), 0}, {0, 0, 1}, -std::copysign(1.18f, y)};
    }
    s.sockets = {{{Socket::cockpit, {.55f, .46f, eyeZ}},
                  {Socket::chase, {-s.half.x, 0, .48f}},
                  {Socket::cargo, {-s.half.x + .44f, 0, .07f}}}};
}
} // namespace
void validate(const VehicleSpec &s) {
    if (!positive(s.mass) || !finite(s.half) || !finite(s.com) ||
        glm::any(glm::greaterThanEqual(glm::abs(s.com), s.half)) || !nonnegative(s.aero.cdA) ||
        !nonnegative(s.aero.downforce) || !nonnegative(s.aero.sideArea) || !positive(s.steerRate) ||
        !positive(s.returnRate) || !positive(s.steerSpeed) || (!s.count && !s.marine) ||
        s.count > maxWheels || s.count % 2)
        throw std::invalid_argument("invalid chassis");
    const auto &b = s.buoyancy;
    auto inside = [&](glm::vec3 x) { return glm::all(glm::lessThanEqual(glm::abs(x), s.half)); };
    if (!inside(b.intakePoint) || !nonnegative(b.floodDepth) || !positive(b.floodSeconds) ||
        !nonnegative(b.swayDamping) || !nonnegative(b.wheelDrag) || !nonnegative(b.heaveDamping) ||
        !finite(b.dragArea) || !finite(b.angularDamping) ||
        glm::any(glm::lessThan(b.dragArea, glm::vec3(0))) ||
        glm::any(glm::lessThan(b.angularDamping, glm::vec3(0))) || !b.count || b.count > b.cells.size())
        throw std::invalid_argument("invalid buoyancy or intake");
    float volume = 0;
    for (unsigned i = 0; i < b.count; ++i) {
        const auto &c = b.cells[i];
        if (!inside(c.center) || !positive(c.radius) || !positive(c.volume))
            throw std::invalid_argument("invalid displacement cell");
        volume += c.volume;
    }
    if (!positive(volume))
        throw std::invalid_argument("invalid displacement volume");
    if (s.marine) {
        const auto &jet = *s.marine;
        if (!inside(jet.point) || !positive(jet.radius) || !positive(jet.thrust) ||
            !(jet.reverseFraction > 0 && jet.reverseFraction <= 1) ||
            !(jet.steerAngle > 0 && jet.steerAngle < 1.5f) || !nonnegative(jet.rudderArea) || b.count < 3)
            throw std::invalid_argument("invalid marine propulsion or hull");
        bool area = false;
        for (unsigned i = 1; i + 1 < b.count; ++i)
            for (unsigned j = i + 1; j < b.count; ++j) {
                auto l = b.cells[i].center - b.cells[0].center;
                auto r = b.cells[j].center - b.cells[0].center;
                area |= std::abs(glm::cross(l, r).z) > 1.e-5f;
            }
        if (!area)
            throw std::invalid_argument("collinear hull samples");
    }
    bool driven = false;
    for (unsigned i = 0; i < s.count; ++i) {
        const auto &w = s.wheels[i];
        if (!finite(w.mount) || !unit(w.axis) || w.axis.z > -.5f || !positive(w.radius) ||
            !positive(w.width) || !positive(w.travel) ||
            !(w.staticLength > 0 && w.staticLength < w.travel) || !positive(w.spring) ||
            !nonnegative(w.compression) || !nonnegative(w.rebound) || !nonnegative(w.antiRoll) ||
            !(w.steerRatio > 0 && w.steerRatio <= 1) || !positive(w.inertia) || !positive(w.brakeTorque) ||
            !(w.maxSteer >= 0 && w.maxSteer < 1.5f) || (w.steering && !w.maxSteer) ||
            w.mount.z + w.staticLength * w.axis.z - w.radius >= -s.half.z ||
            ((i % 2) && w.mount.y >= s.wheels[i - 1].mount.y))
            throw std::invalid_argument("invalid wheel or clearance");
        driven |= w.driven;
    }
    const auto &d = s.drive;
    if ((s.count && !driven) || !positive(d.redline) || !nonnegative(d.idle) || !positive(d.finalDrive) ||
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
    if (s.cabin)
        detail::validateCabin(*s.cabin);
    if (!positive(s.maxSafeExitSpeed))
        throw std::invalid_argument("invalid exit speed");
    if (s.seatCount > s.seats.size() || s.doorCount > s.doors.size())
        throw std::invalid_argument("invalid cabin");
    for (unsigned i = 0; i < s.seatCount; ++i)
        if (!inside(s.seats[i].position) || s.seats[i].door >= s.doorCount)
            throw std::invalid_argument("invalid seat");
    for (unsigned i = 0; i < s.doorCount; ++i) {
        auto &door = s.doors[i];
        if (!inside(door.hinge) || std::abs(door.hinge.y) != s.half.y || !unit(door.axis) ||
            door.axis.z < .9f || !(door.hinge.y * door.angle < 0) || !positive(door.angularSpeed) ||
            !positive(door.minimum) || !(door.minimum <= std::abs(door.angle)) ||
            !positive(door.thickness) || !positive(door.length) || !positive(door.height) ||
            !(std::abs(door.angle) > 0 && std::abs(door.angle) <= 3.142f))
            throw std::invalid_argument("invalid hinge");
    }
    for (auto &p : s.sockets)
        if (!finite(p.position))
            throw std::invalid_argument("invalid socket");
}

namespace {
void passengerDoors(VehicleSpec &s) {
    // Include the movable upper frame and both lower door trims.
    for (unsigned i = 0; i < s.doorCount; ++i) {
        auto &door = s.doors[i];
        door.hinge.z = .237f;
        door.height = 1.534f;
    }
}
} // namespace
VehicleSpec electricSedan() {
    VehicleSpec s;
    for (unsigned i = 0; i < 4; ++i) {
        auto &w = s.wheels[i];
        w.mount = {i < 2 ? 1.36f : -1.36f, i % 2 ? -.79f : .79f, -.255f};
        w.steering = i < 2;
        w.parking = i >= 2;
    }
    displacement(s, .38f, 3.35f, -.13f);
    s.buoyancy.floodDepth = .42f;
    s.buoyancy.floodSeconds = .45f;
    cabin(s, 2, -.095f, .616f);
    passengerDoors(s);
    return s;
}
VehicleSpec trailSuv() {
    auto s = electricSedan();
    s.mass = 2150;
    s.buoyancy.floodDepth = .04f;
    s.buoyancy.floodSeconds = .18f;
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
    displacement(s, .48f, 4.35f, -.18f);
    s.buoyancy.intakePoint.z = -.10f;
    cabin(s, 2, -.10f, .611f);
    passengerDoors(s);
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
    displacement(s, .5f, 6.4f, -.19f);
    cabin(s, 1, .04f, .42f);
    s.cabin = detail::makeCabin(s);
    return s;
}
namespace {
VehicleSpec diesel(float mass, glm::vec3 half, std::initializer_list<float> axles) {
    auto s = trailSuv();
    s.mass = mass;
    s.half = half;
    s.com.z = .58f - half.z;
    s.aero = {5.1f, 0, 21};
    s.steerSpeed = 18;
    s.count = 0;
    for (float x : axles)
        for (float y : {1.f, -1.f}) {
            WheelSpec w;
            w.mount = {x, y, s.com.z - .105f};
            w.steering = x > 0;
            w.driven = w.parking = x < 0;
            w.radius = .505f;
            w.width = .33f;
            w.maxSteer = .61f;
            w.staticLength = .27f;
            w.travel = .49f;
            w.spring = 158000;
            w.compression = 16400;
            w.rebound = 24600;
            w.antiRoll = 60000;
            w.brakeTorque = 16500;
            w.inertia = 9.2f;
            s.wheels[s.count++] = w;
        }
    auto &d = s.drive;
    d.idle = 600;
    d.redline = 2800;
    d.downshift = 950;
    d.upshift = 2360;
    d.gears = 8;
    d.ratios = {9.1f, 6.2f, 4.2f, 3.1f, 2.25f, 1.58f, 1.12f, .81f};
    d.finalDrive = 4.25f;
    d.curve = {{{0, 900}, {800, 1480}, {1300, 2100}, {1900, 1800}, {2800, 0}}};
    displacement(s, .78f, mass * .00145f, .78f - half.z);
    s.buoyancy.dragArea = {6, 16, 20};
    cabin(s, 2, .04f, .42f);
    return s;
}
} // namespace
VehicleSpec heavyTruck8x4() {
    auto s = diesel(18000, {5.05f, 1.24f, 1.34f}, {3.65f, 2.31f, -2.31f, -3.65f});
    // Both steer axles turn about the centre of the rear tandem.
    for (unsigned i : {2u, 3u})
        s.wheels[i].steerRatio = (2.31f + 2.98f) / (3.65f + 2.98f);
    return s;
}
VehicleSpec cityBus() {
    auto s = diesel(12000, {5.85f, 1.24f, 1.41f}, {3.86f, -1.28f, -2.58f});
    s.doorCount = 2;
    s.doors[0] = {{5.52f, -1.24f, -.24f}, {0, 0, 1}, 1.18f, 1.05f, 2.04f};
    s.doors[1] = {{1.32f, -1.24f, -.24f}, {0, 0, 1}, 1.18f, 1.05f, 2.04f};
    s.seats = {{{{4.89f, .67f, -.715f}, 0},
                {{2.47f, .82f, -.715f}, 0},
                {{2.47f, -.82f, -.715f}, 0},
                {{1.61f, .82f, -.715f}, 1}}};
    s.sockets[0].position = {4.98f, .67f, -.004f};
    s.sockets[2].position = {-5.41f, 0, -.95f};
    s.cabin = detail::makeCabin(s);
    return s;
}
VehicleSpec utilityBoat() {
    VehicleSpec s;
    s.mass = 1600;
    s.half = {2.85f, 1.12f, .56f};
    s.com.z = -.16f;
    s.count = 0;
    s.aero = {.95f, 0, 3};
    displacement(s, .4f, 3.2f, s.com.z);
    s.buoyancy.dragArea = {.21f, 3.7f, 6.f};
    s.buoyancy.heaveDamping = 9.f;
    s.buoyancy.angularDamping = {6, 5, 1.2f};
    s.buoyancy.intakePoint = {-2.f, 0, .46f};
    s.marine = MarinePropulsionSpec{{-2.51f, 0, -.39f}, .15f, 8000, .54f, .31f, .085f};
    s.cabin = detail::makeCabin(s);
    s.sockets = {{{Socket::cockpit, {.24f, .32f, .5f}},
                  {Socket::chase, {-2.8f, 0, .5f}},
                  {Socket::cargo, {1.5f, 0, .05f}}}};
    return s;
}
VehicleSpec amphibiousSuv() {
    auto s = trailSuv();
    s.buoyancy.intakePoint.z = .48f;
    s.buoyancy.dragArea = {.83f, 3.6f, 5.f};
    s.buoyancy.swayDamping = 4.f;
    s.buoyancy.angularDamping.z = .48f;
    s.marine = MarinePropulsionSpec{{-2.22f, 0, -.54f}, .12f, 6700, .5f, .35f, .11f};
    return s;
}
} // namespace omg::physics::vehicle
