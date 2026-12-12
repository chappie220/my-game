#pragma once
#include "engine/settlement/region.hpp"

namespace omg::city {
// One record per canonical cube-sphere region. A zero landmass denotes water.
struct LandSurvey {
  unsigned samples{}, dry{}, usable{};
  Id landmass{};
  double landArea{}, buildableArea{}, massArea{};
  bool coast{}, valley{}, plain{}, mountain{}, lakeside{};
  bool recovered{};
};
RegionProfile surveyRegion(const PlanningClimate &, unsigned index, LandSurvey &);
void finishSurvey(const PlanningClimate &, std::span<RegionProfile>, std::span<LandSurvey>);
} // namespace omg::city
