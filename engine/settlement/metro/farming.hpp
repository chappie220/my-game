#pragma once

#include "engine/settlement/metro/plan.hpp"

namespace omg::city::metro {
// A stack-only layout shared by area accounting, distant strips and the
// on-demand page. No field polygons or crop assets are stored in the plan.
struct Strip {
  Id id;
  Quad boundary;
  Crop crop;
  Practice practice;
  double suitability;
};
using Farm = std::array<Strip, 8>;
Farm farmLayout(const Plan &, const Neighborhood &);
unsigned additionalMarkets(const Plan &);
std::vector<unsigned> marketSites(const Plan &, std::span<const unsigned>,
                                  const std::vector<bool> &, unsigned);
void cultivate(Plan &);
void assignFarmJobs(Plan &);
double farmAllocation(const GlobalPlan &, const Place &);
} // namespace omg::city::metro
