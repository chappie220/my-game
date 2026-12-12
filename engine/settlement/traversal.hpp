#pragma once
#include "engine/settlement/global.hpp"
namespace omg::city {
struct CrossingSite {
  Id corridor{};
  unsigned region{};
  glm::dvec3 up{};
  Alignment path;
};
std::vector<CrossingSite> refineTransport(GlobalPlan &, unsigned limit = 32);
Config section(const GlobalPlan &, const CrossingSite &);
} // namespace omg::city
