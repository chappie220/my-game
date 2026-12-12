#include "engine/settlement/agronomy.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace omg::city {
namespace {
// Game planning parameters. Soil coefficients in sand, clay, loam, rocky,
// frozen, organic order. The harvest window is part of the growing period.
// clang-format off
constexpr std::array<CropNeeds, unsigned(Crop::Count)> crops{{
   {"wheat", 16, 10, .46, .24, .78, .45, 3, 1300, .42, 115, 18, .13, 2700, {.58, .84, 1, .26, 0, .91}},
   {"rice", 25, 7, .78, .23, .46, .55, 5, 2300, .91, 134, 15, .055, 1600, {.18, 1, .87, .06, 0, .79}},
   {"maize", 21, 7, .51, .28, .81, .48, 4, 1880, .69, 112, 20, .14, 2400, {.53, .73, 1, .22, 0, .9}},
   {"barley", 12, 10, .36, .2, .82, .31, 2.5, 850, .27, 90, 15, .16, 3500, {.76, .7, .9, .39, 0, .8}},
   {"sugarcane", 26, 7, .61, .30, .78, .49, 5.5, 4900, 1, 305, 48, .11, 1450, {.34, .82, 1, .11, 0, .96}},
   {"fruit", 22, 7, .51, .30, .83, .51, 3.2, 2450, .74, 185, 31, .18, 2000, {.6, .74, .96, .31, 0, .91}},
   {"vegetables", 18, 7, .61, .21, .78, .62, 3.8, 720, .79, 69, 19, .105, 1900, {.49, .68, .94, .16, 0, 1}},
   {"tea", 20, 7, .56, .28, .86, .44, 3.6, 2050, .67, 171, 28, .24, 2200, {.42, .58, .96, .44, 0, 1}},
   {"forage", 14, 12, .44, .18, .67, .28, 2.2, 660, .32, 84, 22, .22, 3200, {.72, .78, .72, .6, 0, .86}},
   {"timber", 15, 13, .6, .29, .78, .32, 2.8, 780, .33, 113, 35, .32, 3400, {.57, .72, .68, .74, 0, .92}},
}};
// clang-format on

double unit(double x) { return std::clamp(x, 0., 1.); }
double fit(double x, double target, double width) {
  double d = (x - target) / width;
  return std::exp(-d * d);
}
void validate(const Features &f) {
  for (double v :
       {f.nutrients, f.moisture, f.drainage, f.water, f.humidity, f.river,
        f.seasonality, f.protection, f.flood, f.vegetation, f.coast})
    if (!(v >= 0 && v <= 1))
      throw std::invalid_argument("invalid agricultural fraction");
  for (double v :
       {f.temperature, f.slope, f.depth, f.precipitation, f.summerRain,
        f.winterRain, f.evaporation, glm::length(f.wind)})
    if (!(v >= 0 && v < 1.e9))
      throw std::invalid_argument("invalid agricultural input");
  if (!std::isfinite(f.elevation) || f.soil < env::Soil::sand ||
      f.soil > env::Soil::organic || f.cover < Cover::Ocean ||
      f.cover > Cover::Bare)
    throw std::invalid_argument("invalid agricultural site");
}
} // namespace

const CropNeeds &needs(Crop crop) { return crops.at(unsigned(crop)); }
double dailyWater(Crop crop) { return needs(crop).water; }
std::string_view name(Crop crop) { return needs(crop).label; }
Agronomy agronomy(const Features &f) {
  validate(f);
  Agronomy a;
  // Integrate the positive part of T - 5 over one sinusoidal model year.
  // The 48 h mean has already been corrected for the cell elevation.
  double mean = f.temperature - 273.15;
  double amplitude = 1.5 + 22. * f.seasonality * (1. - .38 * f.coast);
  auto arc = [&](double threshold) {
    return std::acos(std::clamp((threshold - mean) / amplitude, -1., 1.));
  };
  const auto theta = arc(5.);
  a.degreeDays =
      std::max(0., 365. / std::numbers::pi *
                       ((mean - 5.) * theta + amplitude * std::sin(theta)));
  // Model night cooling using humidity and the seasonal temperature envelope.
  a.frostFree = 365. / std::numbers::pi * arc(3. + 3. * (1. - f.humidity));
  // Missing short-day or long-day rain is not evidence for a seasonal drought.
  a.rainfall = .75 * f.precipitation + .18 * f.summerRain + .07 * f.winterRain;
  double demand = std::max(0., .10 * (mean + 5.)) * (1.25 - .6 * f.humidity) +
                  .035 * glm::length(f.wind);
  a.evapotranspiration = .72 * demand + .28 * f.evaporation;
  if (f.cover == Cover::Ice || f.cover == Cover::Ocean ||
      f.cover == Cover::Wetland || f.soil == env::Soil::frozen ||
      f.protection > .85 || f.flood >= .8 || mean + amplitude <= 5.)
    return a;
  const double moisture =
      unit(.54 * f.moisture + .28 * f.water + .18 * unit(a.rainfall / 4.));
  const double available =
      std::max(0., a.rainfall + 5. * f.water + 2. * f.moisture -
                       .5 * a.evapotranspiration);
  for (unsigned i = 0; i < crops.size(); ++i) {
    const auto &c = crops[i];
    double duration = unit(a.frostFree / c.growingDays);
    double harvest =
        unit((a.frostFree - c.growingDays + c.harvestDays) / c.harvestDays);
    double thermal =
        fit(mean + .35 * amplitude, c.optimum, c.tolerance) *
        unit(a.degreeDays / c.degreeDays) *
        std::lerp(1., .7 * duration + .3 * harvest, c.frostSensitivity);
    double soil = c.soil[unsigned(f.soil)] * unit(f.depth / c.depth) *
                  (1. - .8 * std::abs(f.drainage - c.drainage)) *
                  (.45 + .55 * unit(f.nutrients / c.nutrients));
    double supply = unit(available / c.water);
    // Bunded rice land can retain local runoff. Regional water still caps
    // the score. The distribution network separately budgets actual draw.
    bool paddy = Crop(i) == Crop::Rice;
    double rootWater = moisture + (paddy ? .4 * f.water * f.river : 0.);
    double hydration = fit(rootWater, c.moisture, .43) * std::sqrt(supply);
    if (paddy)
      hydration *= unit(f.water / .48);

    double land = unit((c.elevation - f.elevation) / 450.) *
                  unit((c.slope - f.slope) / (.65 * c.slope)) *
                  (1. - f.protection) * (1. - f.flood);
    if (Crop(i) == Crop::Tea)
      land *= .55 + .45 * unit(f.elevation / 600.);
    if (Crop(i) == Crop::Fruit)
      land *= .81 + .19 * unit(f.slope / .035);
    if (Crop(i) == Crop::Timber)
      land *= .51 + .49 * f.vegetation;
    a.scores[i] = unit(soil * thermal * land * hydration);
  }
  return a;
}
} // namespace omg::city
