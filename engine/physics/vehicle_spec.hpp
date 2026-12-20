#pragma once
#include <array>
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
struct SeatSpec {
    glm::vec3 position;
    unsigned door;
};
struct DoorSpec {
    glm::vec3 hinge, axis;
    float angle;
};
enum class Socket { cockpit, chase, cargo };
struct SocketSpec {
    Socket name;
    glm::vec3 position;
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
};
void validate(const VehicleSpec &);
VehicleSpec electricSedan();
VehicleSpec trailSuv();
VehicleSpec utilityTruck();
} // namespace omg::physics::vehicle
