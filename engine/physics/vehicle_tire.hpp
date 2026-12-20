#pragma once
#include "engine/physics/vehicle_occupant.hpp"
#include "engine/physics/vehicle_cabin.hpp"

namespace omg::physics::vehicle::detail {
struct Vehicle {
    VehicleSpec spec;
    rigid::BodyHandle body;
    glm::mat3 inverse;
    VehicleInput input{};
    Wrench pending{}; // linear & angular impulses retained until a successful step
    Wrench pushes{};  // pedestrian impulses expire on any trial, including Pending
    double pushUsed{};
    VehicleSnapshot previous{}, current{}, trial{};
    float shiftDelay{}, nextDelay{};
    float reach{};
    bool restartRequested{}, rightingRequested{};
    VehicleInput latched{};
    Passengers passengers;
    std::unique_ptr<Cabin> cabin;
    void updateReach();
};
struct DriveSplit {
    bool onRoad, brakeForShift;
    double pumpFraction{};
};
Coverage fluid(Vehicle &, const rigid::State &, const WaterQuery &, std::uint64_t tick, glm::vec3 gravity,
               Wrench &, double dt, DriveSplit &);
void ignition(Vehicle &, double dt);
std::optional<rigid::World::TrialMotion> solve(Vehicle &, const rigid::State &, const rigid::StaticView &,
                                               glm::vec3 gravity, RoadWeather, Wrench, double fixedDelta,
                                               const WaterQuery *, std::uint64_t tick);
} // namespace omg::physics::vehicle::detail
