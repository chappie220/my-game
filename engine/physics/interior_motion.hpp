#pragma once
#include "engine/settlement/interior.hpp"

namespace omg::city::home {
inline constexpr double bodyRadius = .26, bodyHeight = 1.80, stepHeight = .215;
struct Collision {
  const Plan &plan;
  std::span<const Box> furniture;
  std::span<const double> doors; // open fractions in plan order
  // Survey or pavement in local coordinates; used outside the building only.
  std::function<double(Point)> outside;
};
// All inputs and outputs are local to the building. Feet are grounded.
Vec walk(const Collision &, Vec feet, Point displacement);
bool canStand(const Collision &, Vec feet);
bool doorClear(const Door &, double current, double next, Vec feet);
} // namespace omg::city::home
