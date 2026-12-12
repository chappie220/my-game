#pragma once
#include "engine/settlement/metro/stream.hpp"

namespace omg::city::metro {
struct Shot {
  glm::dvec3 eye{};
  double yaw{}, pitch{}, range{}, fov{};
  glm::dvec3 forward() const;
};
// A continuous free camera flight between two surveyed poses. Navigation
// may redirect a flight from its exact current position and orientation.
struct Flight {
  Shot from, to;
  double elapsed{}, duration{};
  Flight(Shot, Shot);
  Shot advance(double seconds);
  bool arrived() const { return elapsed >= duration; }
};
struct Traverse {
  Point seam{}, direction{};
  unsigned before{none}, after{none};
  double from{}, to{};
  explicit Traverse(const Plan &);
  Point location(double t) const;
};
} // namespace omg::city::metro
