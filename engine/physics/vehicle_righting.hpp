#pragma once

#include "engine/physics/vehicle_tire.hpp"

namespace omg::physics::vehicle::detail {
// Called on a fresh trial. A missing swept volume rejects the entire world tick.
Coverage righting(Vehicle &, const rigid::State &, const rigid::StaticView &, const rigid::World &,
                  glm::vec3 gravity, Wrench &external, double dt);
} // namespace omg::physics::vehicle::detail
