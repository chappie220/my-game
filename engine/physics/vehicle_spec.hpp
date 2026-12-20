#pragma once
#include <array>
#include <optional>
#include <glm/glm.hpp>

namespace omg::physics::vehicle {
// SI units, radians, chassis +X forward, +Y left, +Z up. Wheel pairs share an axle.
inline constexpr unsigned maxWheels = 8;
struct WheelSpec {
    glm::vec3 mount{}, axis{0, 0, -1};
    float radius = .335f, width = .225f, travel = .28f, staticLength = .18f;
    float spring = 36000, compression = 3200, rebound = 4200, antiRoll = 12000;
    float inertia = 1.55f, maxSteer = .56f, brakeTorque = 2350;
    bool steering{}, driven = true, parking{};
    float steerRatio = 1; // relative to the lead axle
};
enum class Drive { electric, combustion };
struct TorqueKey {
    float rpm, nm;
};
struct DrivetrainSpec {
    Drive type = Drive::electric;
    float idle = 0, redline = 13500, upshift = 0, downshift = 0, finalDrive = 9, reverse = 1, regen = 60;
    std::array<float, 8> ratios{1};
    unsigned gears = 1;
    std::array<TorqueKey, 8> curve{{{0, 380}, {4300, 380}, {10500, 155}, {13500, 0}}};
    unsigned keys = 4;
};
struct AeroSpec {
    float cdA = .61f, downforce = .13f, sideArea = 3.7f;
};
inline constexpr unsigned maxDoors = 8, maxSeats = 8;
struct CabinBox {
    glm::vec3 center, half;
};
struct CabinSpec {
    CabinBox bounds, entrance; // COM frame, walkable envelope & threshold
    std::array<CabinBox, 16> solids{};
    unsigned count{};
};
struct SeatSpec {
    glm::vec3 position;
    unsigned door;
};
struct DoorSpec {
    glm::vec3 hinge, axis;
    float angle;
    float length = .94f, height = 1.04f, thickness = .055f, angularSpeed = 2.8f, minimum = .93f;
};
enum class Socket { cockpit, chase, cargo };
struct SocketSpec {
    Socket name;
    glm::vec3 position;
};
// Effective displacement cells with a spherical vertical volume profile.
// All points (including intake and pump) are relative to the box centre.
struct FloatCell {
    glm::vec3 center;
    float radius, volume;
};
struct BuoyancySpec {
    std::array<FloatCell, 12> cells{};
    unsigned count{};
    glm::vec3 intakePoint{};
    float floodDepth = .04f, floodSeconds = .18f;
    glm::vec3 dragArea{1.6f, 4.f, 5.f}; // effective full-immersion CdA (m^2)
    float wheelDrag = 1.05f, heaveDamping = 4.f, swayDamping = 1.7f;
    glm::vec3 angularDamping{3, 3, 1}; // per second at full immersion
};
struct MarinePropulsionSpec {
    glm::vec3 point;
    float radius, thrust, reverseFraction, steerAngle, rudderArea;
};
struct VehicleSpec {
    float mass = 1650;
    glm::vec3 half{2.12f, .89f, .51f}, com{0, 0, -.23f};
    std::array<WheelSpec, maxWheels> wheels{};
    unsigned count = 4;
    DrivetrainSpec drive;
    AeroSpec aero;
    float steerRate = 1.7f, returnRate = 2.6f, steerSpeed = 12;
    std::array<SeatSpec, 8> seats{};
    std::array<DoorSpec, 8> doors{};
    unsigned seatCount{}, doorCount{};
    std::array<SocketSpec, 3> sockets{};
    BuoyancySpec buoyancy;
    std::optional<MarinePropulsionSpec> marine;
    std::optional<CabinSpec> cabin;
    float maxSafeExitSpeed = 1.5f;
};
void validate(const VehicleSpec &);
VehicleSpec electricSedan();
VehicleSpec trailSuv();
VehicleSpec utilityTruck();
VehicleSpec cityBus();
VehicleSpec heavyTruck8x4();
VehicleSpec utilityBoat();
VehicleSpec amphibiousSuv();
} // namespace omg::physics::vehicle
