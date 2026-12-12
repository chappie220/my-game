#pragma once
#include "engine/settlement/global.hpp"
#include "engine/planet/coordinates.hpp"
namespace omg::city {
Ground routeGround(const planet::Definition &, const planet::Tangent &, Point);
struct CrossingSite {
  Id corridor{};
  unsigned region{};
  glm::dvec3 up{};
  Alignment path;
};
std::vector<CrossingSite> refineTransport(GlobalPlan &, unsigned limit = 32);
Config section(const GlobalPlan &, const CrossingSite &);
} // namespace omg::city
