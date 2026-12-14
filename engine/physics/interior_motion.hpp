#pragma once
#include "engine/settlement/interior.hpp"

namespace omg::city::home {
inline constexpr double bodyRadius = .26, bodyHeight = 1.80, stepHeight = .215;
// XY in local box coordinates, Z at building height. An upright disc is
// invariant under this frame change, so rotated props also use the exact cast.
struct OrientedBody {
  Box local;
  Point origin{};
  double yaw{};
};
struct Collision {
  const Plan &plan;
  std::span<const Box> furniture;
  std::span<const double> doors; // open fractions in plan order
  // Survey or pavement in local coordinates; used outside the building only.
  std::function<double(Point)> outside;
  std::span<const OrientedBody> oriented{};
  // A shin may straddle two risers on treads shorter than bodyRadius.
  // This never increases the stepHeight accepted by the foot centre.
  double shinClearance{stepHeight};
};
// All inputs and outputs are local to the building. Feet are grounded.
Vec walk(const Collision &, Vec feet, Point displacement);
bool canStand(const Collision &, Vec feet);
bool doorClear(const Door &, double current, double next, Vec feet);
} // namespace omg::city::home
