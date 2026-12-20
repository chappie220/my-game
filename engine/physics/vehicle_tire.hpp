#pragma once
#include "engine/physics/vehicle_controller.hpp"

namespace omg::physics::vehicle::detail {
struct Vehicle {
    VehicleSpec spec;
    rigid::BodyHandle body;
    glm::mat3 inverse;
    VehicleInput input{};
    Wrench pending{}; // linear & angular impulses retained until a successful step
    VehicleSnapshot previous{}, current{}, trial{};
    float shiftDelay{}, nextDelay{};
    float reach{};
    void updateReach();
};
std::optional<rigid::World::TrialMotion> solve(Vehicle &, const rigid::State &, const rigid::StaticView &,
                                               glm::vec3 gravity, RoadWeather, Wrench, float dt);
} // namespace omg::physics::vehicle::detail
