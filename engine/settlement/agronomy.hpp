#pragma once
#include "engine/settlement/region.hpp"
namespace omg::city {
struct CropNeeds {
  std::string_view label;
  double optimum, tolerance;                   // degrees Celsius
  double moisture, depth, drainage, nutrients; // depth in metres, others [0,1]
  double water, degreeDays, frostSensitivity;  // mm/day, base 5 C, [0,1]
  unsigned growingDays, harvestDays; // harvest window at end of growing season
  double slope, elevation;    // slope tangent and elevation ceiling in metres
  std::array<double, 6> soil; // env::Soil order
};
struct Agronomy {
  Scores scores{};
  double degreeDays{}, frostFree{}, rainfall{}, evapotranspiration{};
};
const CropNeeds &needs(Crop);
double dailyWater(Crop);
std::string_view name(Crop);
Agronomy agronomy(const Features &);
} // namespace omg::city
