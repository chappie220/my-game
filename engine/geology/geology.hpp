#pragma once
#include "engine/planet/coordinates.hpp"
namespace omg::geology {
using V = glm::dvec3;
using Id = std::uint64_t;
struct Province {
  double fault, volcanic, karst, basin, strike;
};
struct Survey {
  planet::Definition planet;
  planet::Tangent frame;
  Id region;
  Province at(V local) const;
};
Id mix(Id);
double fraction(Id);
} // namespace omg::geology
