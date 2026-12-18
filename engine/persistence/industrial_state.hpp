#pragma once
#include "engine/employment/maintenance.hpp"
#include "engine/employment/waterfront.hpp"
#include "engine/geology/deposits.hpp"
#include "engine/industry/civilization.hpp"
#include "engine/industry/line.hpp"
#include "engine/transport/maritime.hpp"
#include "engine/transport/passenger.hpp"
#include "engine/underground/laboratory.hpp"
namespace omg::planet {
struct IndustrialState {
  std::uint64_t layout{}, home{}, route{}, vehicle{}, tick{};
  transport::Bus bus;
  std::optional<transport::Passenger> rider;
  // During a door crossing the cabin-local position interpolates from the
  // captured step origin. Negative remaining time denotes disembarking.
  int crossing{};
  glm::dvec3 stepFrom{}, feet{};
  double yaw{}, pitch{};
  std::array<bool, 2> open{};
  industry::Line line;
  geology::Depletion mined;
  underground::Lift lift;
  bool miscalibrated{};
  transport::Mobility mobility;
  transport::Journey journey;
  transport::Voyage voyage;
  industry::Civilization civilization;
  employment::Waterfront worksite;
  energy::Controls controls;
  industry::SupplyChain chain;
  employment::ServiceOrder inspection;
  bool operator==(const IndustrialState &) const = default;
};
} // namespace omg::planet
