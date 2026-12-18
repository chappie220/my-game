#pragma once
#include "engine/underground/occupancy.hpp"
namespace omg::underground {
enum class Kind { Karst, River, Fissure, Drift };
struct Passage {
  Kind kind;
  V portal;
  double phase, span, lake;
  double floor(Point) const;
  double voidDistance(V) const;
  double density(V) const;
  double daylight(double run) const;
};
Passage skeleton(const geology::Survey &, Kind, V);
} // namespace omg::underground
