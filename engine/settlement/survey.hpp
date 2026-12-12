#pragma once
#include "engine/settlement/region.hpp"

namespace omg::city {
// Samples at (2,5,8,11,14)² on a 16-interval patch include the climate anchor.
// Bits are y-major, low x first. A region can contain disconnected islands.
inline constexpr double minimumRecoveredWater = .02;
// Share the glacial veto with the finer metropolitan corner survey.
inline constexpr double maximumSettlementIce = .4;
struct LandComponent {
  Id id{};
  unsigned mask{};
  double area{}; // total connected area across all six faces, m²
};
struct LandSurvey {
  unsigned samples{}, dry{}, usable{};
  Id landmass{}; // component under the selected anchor, zero for no land
  double landArea{}, buildableArea{}, massArea{};
  bool coast{}, valley{}, plain{}, mountain{}, lakeside{};
  bool recovered{};
  unsigned anchor{12}, dryMask{}, usableMask{};
  // Dry midpoints on internal and outward-facing probe boundaries.
  std::array<unsigned, 4> links{};
  std::vector<LandComponent> components;
};
// Observe and classify independently, then blend and join on a canonical
// (face,y,x) barrier. Repeated classification overwrites the same raw scores.
RegionProfile observedCenter(const PlanningClimate &, unsigned index);
RegionProfile surveyRegion(const PlanningClimate &, unsigned index,
                           LandSurvey &);
void classifySurvey(RegionProfile &, const LandSurvey &);
void finishSurvey(const PlanningClimate &, std::span<RegionProfile>,
                  std::span<LandSurvey>);
namespace detail {
void labelLandmasses(const PlanningClimate &, std::span<const RegionProfile>,
                     std::span<LandSurvey>);
}
} // namespace omg::city
