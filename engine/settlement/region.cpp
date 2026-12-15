#include "engine/environment/world.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/survey.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <numeric>
#include <unordered_set>

namespace omg::city {
namespace {
double unit(double x) { return std::clamp(x, 0., 1.); }
double fit(double x, double optimum, double width) {
  double d = (x - optimum) / width;
  return std::exp(-d * d);
}
template <size_t N>
std::array<double, N> normalize(std::array<double, N> scores) {
  const double sum = std::accumulate(scores.begin(), scores.end(), 0.);
  for (double &v : scores)
    v /= sum;
  return scores;
}

Features observe(const planet::Definition &def, const env::World &world,
                 unsigned i) {
  const auto &c = world.grid()[i];
  const auto &b = world.communities()[i];
  const auto s = planet::sample(def, c.up);
  Features f;
  auto angles = planet::angles(c.up);
  f.latitude = angles.x;
  f.longitude = angles.y;
  f.area = c.area;
  f.elevation = c.height;
  f.slope = c.slope;
  f.macroSuitability=s.macroSuitability;
  for (unsigned j : c.adjacent) {
    const auto &n = world.grid()[j];
    double d = planet::arcDistance(c.up, n.up, def.radius);
    f.curvature += (n.height - c.height) / (d * d);
    f.coast += .25 * (c.ocean != n.ocean);
  }
  f.geology = s.ice > .4                ? Geology::Glacial
              : s.rock + s.gravel > .44 ? Geology::Bedrock
              : s.sand > .42            ? Geology::Sand
                                        : Geology::Sediment;
  f.temperature = b.mean;
  f.precipitation = b.rain;
  f.humidity = c.rh;
  // The two-day spin-up does not measure an annual thermal amplitude.
  const auto &orbit = world.orbit();
  const auto solstice = 6 * orbit.yearDays;
  f.seasonality =
      unit(std::abs(env::sunlight(orbit, solstice, c).daylightHours -
                    env::sunlight(orbit, 3 * solstice, c).daylightHours) /
           orbit.rotationHours);
  f.receiver = c.receiver;
  f.flow = c.flow;
  f.wind = c.wind;
  f.watershed = c.basin;
  f.summerRain = b.summerRain;
  f.winterRain = b.winterRain;
  f.evaporation = c.evap * 24;
  f.depth = c.capacity * .001 / std::max(.05, c.porosity);
  f.drainage = unit(c.permeability / (1. + c.permeability));
  f.soil = c.soil;
  if (c.ocean) {
    f.cover = Cover::Ocean;
    f.protection = 1.;
    return f;
  }
  f.moisture = unit(c.moisture / c.capacity);
  f.nutrients = c.nutrients;
  f.river = unit(.4 * s.incision + .35 * unit(std::log1p(f.flow) / 7.) +
                 .25 * (1. - c.area / c.catchment));
  f.water = .4 * f.moisture + .25 * unit(c.groundwater / 20.) + .2 * f.river +
            .15 * unit(b.rain / 4.);
  f.vegetation = .5 * c.vegetation + .5 * s.vegetation;
  f.cover = s.ice > .4           ? Cover::Ice
            : b.weights[9] > .5  ? Cover::Wetland
            : f.vegetation > .5  ? Cover::Forest
            : f.vegetation > .12 ? Cover::Grass
                                 : Cover::Bare;
  f.resources = unit(.4 * (s.rock + s.gravel) + .35 * f.vegetation +
                     .25 * c.nutrients * s.soil);
  f.protection = unit(s.ice + b.weights[9] + .2 * f.vegetation * b.weights[0]);
  f.flood = unit((6. - c.height) / 6.) + .55 * unit(c.water / 50.) +
            .25 * f.river + .2 * unit((c.spill - c.height) / 5.);
  f.flood = unit(f.flood);
  return f;
}

void classify(RegionProfile &p) {
  auto &f = p.features;
  const double t = f.temperature;
  const double mild = fit(t, 290., 20.);
  const double warm = unit((t - 284.) / 15.);
  const double rain = unit(f.precipitation / 4.);
  const double dry = 1. - (.4 * f.humidity + .3 * rain + .3 * f.water);
  const double relief = unit(std::abs(f.curvature) * f.area / 5000.);
  const double flat = unit(1. - f.slope / .15) * (1. - .35 * relief);
  const double access = unit(.5 * flat + .32 * f.river + .65 * f.coast);
  f.accessibility = access;
  f.geologicalRisk = unit(.55 * (1. - flat) + .25 * f.flood +
                          .2 * (f.geology == Geology::Sand));
  p.geological = normalize(
      Blend{.02 + (f.geology == Geology::Bedrock) + relief,
            .02 + (f.geology == Geology::Sediment) + flat * f.river,
            .02 + (f.geology == Geology::Sand) + dry * .2,
            .02 + (f.geology == Geology::Glacial) + unit((270. - t) / 20.)});
  p.ecological = normalize(
      Blend{.02 + f.vegetation, f.river + f.flood + (f.cover == Cover::Ocean),
            dry * (1. - f.vegetation), f.protection + (f.cover == Cover::Ice)});
  const double soil =
      (.45 + .55 * f.nutrients) * (f.soil == env::Soil::frozen  ? .1
                                   : f.soil == env::Soil::rocky ? .3
                                   : f.soil == env::Soil::sand  ? .5
                                                                : 1.);
  const double growing = unit((t - 270.) / 16.) * (1. - .6 * f.seasonality);
  const double fertile =
      soil * growing * flat * (1. - f.protection) * (1. - f.flood);
  p.climate = normalize(Blend{.01 + unit((285. - t) / 16.) + .3 * f.seasonality,
                              fit(t, 286., 10.), warm * (1. - dry), dry * dry});
  p.geography =
      normalize(Blend{flat, .03 + unit(f.elevation / 2600.) + 1. - flat,
                      f.river + unit(f.curvature * f.area / 3500.), f.coast});
  p.agroEcology = normalize(Blend{.05 + f.vegetation * (1. - fertile),
                                  fertile * (.6 * rain + .4 * f.moisture),
                                  fertile * (1. - rain) * f.water,
                                  (1. - fertile) * (1. - f.vegetation)});
  p.terms = {.30 * flat * (1. - f.flood), .24 * f.water, .21 * mild,
             .11 * f.resources,           .14 * access,  -.42 * f.protection};
  if (f.cover == Cover::Ocean)
    p.excluded = "ocean";
  else if (f.cover == Cover::Ice)
    p.excluded = "ice";
  else if (f.protection > .85)
    p.excluded = "habitat";
  else if (f.flood >= .8)
    p.excluded = "flood";
  else if (f.slope > .11)
    p.excluded = "slope";
  if (p.excluded.empty()) {
    p.suitability = unit(std::accumulate(p.terms.begin(), p.terms.end(), 0.));
    // A ranking prior only after the water, ice, habitat, flood and slope
    // vetoes above. Rough/flooded sites cannot be revived by a strong score.
    if(f.macroSuitability>=0. && p.suitability>.12)
      p.suitability=unit(std::lerp(p.suitability,f.macroSuitability,.22));
    p.capacity = static_cast<Id>(f.area * 1.e-6 * (90. + 150. * f.water) *
                                 p.suitability * p.suitability);
    const double wet = .5 * f.moisture + .3 * f.water + .2 * rain;
    p.crops = {fertile * fit(t, 289., 11.) * fit(wet, .42, .38),
               fertile * fit(t, 299., 8.) * unit(wet / .7) *
                   unit(f.water / .55),
               fertile * fit(t, 296., 10.) * fit(wet, .5, .4),
               fertile * fit(t, 283., 12.) * fit(wet, .34, .37)};
    p.agriculture = std::ranges::max(p.crops);
  }
  const double active = p.suitability;
  const double service = active * access * (1. - f.geologicalRisk);
  p.industrial = normalize(
      Blend{service * f.resources * f.water, service * (.3 + f.coast),
            p.agriculture * access, .05 + f.protection + 1. - active});
  p.settlement = normalize(Blend{p.agriculture, access * active,
                                 f.resources * active, 1. - .95 * active});
  p.morphology =
      normalize(Blend{active * flat, .1 + access * (f.river + f.coast),
                      1. - active, 1. - flat});
  p.culture = normalize(
      Blend{.1 + f.vegetation * (1. - .6 * dry),
            .2 + f.resources + (f.geology == Geology::Bedrock ? .3 : 0.),
            warm * (.25 + dry), f.flood + rain * .4});
}

void design(RegionProfile &p) {
  const auto &f = p.features;
  const auto &[compact, linear, dispersed, terraced] = p.morphology;
  const auto &[timber, stone, court, raised] = p.culture;
  auto &a = p.architecture;
  a.timber = timber;
  a.pitched = unit(.15 + .55 * f.seasonality + .5 * timber + .4 * raised);
  a.lightness =
      unit(.35 + .48 * court + .25 * unit((f.temperature - 280.) / 22.));
  a.height =
      normalize(std::array{.18 + dispersed + terraced, .2 + linear + compact,
                           compact * p.suitability});
  a.footprint = normalize(std::array{
      .2 + terraced + timber, .35 + linear + stone, .1 + court + compact});
  p.roads = normalize(Blend{compact * p.suitability, .1 + compact + linear,
                            .3 + linear + terraced, .45 + dispersed});
  p.density = p.excluded.empty() ? 15. + 210. * compact + 65. * linear : 0.;
  p.waterPerCapita =
      95. + 55. * unit((f.temperature - 280.) / 20.) + 25. * compact;
  p.powerPerCapita =
      350. + 850. * unit(std::abs(f.temperature - 292.) / 25.) + 220. * compact;
  p.drainage = 4. + 2. * f.precipitation + 10. * f.flood;
}
} // namespace

std::vector<RegionProfile> classifyRegions(const planet::Definition &def,
                                           unsigned level) {
  return classifyRegions(PlanningClimate(def, level));
}

PlanningClimate::PlanningClimate(const planet::Definition &def,
                                 unsigned gridLevel)
    : definition(def), level(gridLevel), snapshot([&] {
        auto state = std::make_shared<env::World>(def, gridLevel, 0);
        state->advance(48);
        return state;
      }()) {}

RegionProfile observedCenter(const PlanningClimate &climate, unsigned i) {
  const auto &world = *climate.snapshot;
  const auto &def = climate.definition;
  const auto &c = world.grid().at(i);
  Id key = derive(def.id, 0x524547, def.seed);
  key = derive(key, def.topology, std::bit_cast<Id>(def.radius));
  key = derive(key, def.generator, regionalAddressVersion);
  if(def.macro.tier) key=derive(key,0x4d4143524fULL+def.macro.tier,def.macro.model);
  RegionProfile p;
  p.worldKey = key;
  p.id = derive(key, climate.level, i);
  p.tile = c.tile;
  p.up = c.up;
  p.adjacent = c.adjacent;
  p.features = observe(def, world, i);
  return p;
}

void classifySurvey(RegionProfile &p, const LandSurvey &s) {
  p.blended = false;
  p.excluded = {};
  p.capacity = 0;
  p.crops = {};
  p.suitability = p.agriculture = 0.;
  if (s.recovered) {
    if (!s.usable)
      p.excluded = "no buildable dry site";
    else if (p.features.water < minimumRecoveredWater)
      p.excluded = "insufficient freshwater";
  }
  classify(p);
  if (s.recovered && p.excluded.empty()) {
    // Freshwater recharge is uncertain off the climate-grid land mask.
    // The subcell survey cannot borrow ocean area or ocean groundwater.
    auto &f = p.features;
    p.capacity = Id(s.buildableArea * 1.e-6 * (90. + 150. * f.water) *
                    p.suitability * p.suitability * f.water);
  } else if (!s.recovered && p.capacity) {
    p.capacity =
        Id(p.capacity * std::min(1., s.buildableArea / p.features.area));
  }
}

namespace {
void blendRegions(std::span<RegionProfile> profiles) {
  std::unordered_set<Id> ids;
  for (auto &p : profiles)
    if (!ids.insert(p.id).second)
      throw std::runtime_error("region ID collision");
  // One Jacobi step across all faces. Keep the hard masks and measured
  // features intact, staging just one four-component field at a time.
  std::vector<Blend> raw(profiles.size());
  for (auto member : {&RegionProfile::climate, &RegionProfile::geography,
                      &RegionProfile::agroEcology, &RegionProfile::settlement,
                      &RegionProfile::morphology, &RegionProfile::culture,
                      &RegionProfile::geological, &RegionProfile::industrial,
                      &RegionProfile::ecological}) {
    std::ranges::transform(profiles, raw.begin(), member);
    for (unsigned i = 0; i < profiles.size(); ++i) {
      auto &p = profiles[i];
      if (p.features.cover == Cover::Ocean)
        continue;
      auto &blend = p.*member;
      for (unsigned j : p.adjacent)
        if (profiles[j].features.cover != Cover::Ocean)
          for (unsigned k = 0; k < blend.size(); ++k)
            blend[k] += .1 * (raw[j][k] - raw[i][k]);
    }
  }
  for (auto &p : profiles) {
    design(p);
    p.blended = true;
  }
}
} // namespace

std::vector<RegionProfile> classifyRegions(const PlanningClimate &climate) {
  std::vector<RegionProfile> profiles(climate.snapshot->grid().size());
  for (unsigned i = 0; i < profiles.size(); ++i) {
    profiles[i] = observedCenter(climate, i);
    classify(profiles[i]);
  }
  blendRegions(profiles);
  return profiles;
}

void finishSurvey(const PlanningClimate &climate,
                  std::span<RegionProfile> profiles,
                  std::span<LandSurvey> survey) {
  const auto &cells = climate.snapshot->grid();
  if (profiles.size() != cells.size() || survey.size() != cells.size())
    throw std::invalid_argument("incomplete global survey");
  for (unsigned i = 0; i < profiles.size(); ++i)
    if (profiles[i].tile != cells[i].tile ||
        profiles[i].adjacent != cells[i].adjacent)
      throw std::invalid_argument("misaddressed survey");
  // A single replacement may arrive alongside already blended neighbors.
  // Reconstruct raw weights from observations, never smooth a second time.
  for (unsigned i = 0; i < profiles.size(); ++i)
    if (profiles[i].blended) {
      bool missing = profiles[i].excluded == "unclassified";
      classifySurvey(profiles[i], survey[i]);
      if (missing)
        profiles[i].excluded = "unclassified";
    }
  detail::labelLandmasses(climate, profiles, survey);
  blendRegions(profiles);
}
} // namespace omg::city
