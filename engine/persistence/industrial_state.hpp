#pragma once
#include "engine/industry/line.hpp"
#include "engine/transport/bus.hpp"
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
  bool operator==(const IndustrialState &) const = default;
};
} // namespace omg::planet
