#include "engine/settlement/region.hpp"
#include "engine/environment/world.hpp"
#include "engine/planet/coordinates.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <numeric>
#include <set>

namespace omg::city {
namespace {
template <size_t N> void checkBlend(const std::array<double, N> &values) {
  for (double value : values)
    EXPECT_TRUE(value >= 0. && value <= 1.);
  EXPECT_NEAR(std::accumulate(values.begin(), values.end(), 0.), 1., 1.e-12);
}

TEST(Regions, ReplaysFeaturesFromTheSameEnvironmentalEpoch) {
  const planet::Definition def;
  auto profiles = classifyRegions(def, 2);
  env::World reference(def, 2, 0);
  reference.advance(48);
  ASSERT_EQ(profiles.size(), reference.grid().size());
  double area = 0.;
  bool channel = false;
  for (unsigned i = 0; i < profiles.size(); ++i) {
    const auto &p = profiles[i];
    const auto &f = p.features;
    const auto &c = reference.grid()[i];
    const auto &b = reference.communities()[i];
    EXPECT_EQ(p.tile, c.tile);
    EXPECT_EQ(p.adjacent, c.adjacent);
    EXPECT_LT(glm::distance(p.up, planet::geographic(f.latitude, f.longitude)),
              1.e-14);
    EXPECT_EQ(f.area, c.area);
    EXPECT_EQ(f.elevation, c.height);
    EXPECT_EQ(f.slope, c.slope);
    EXPECT_EQ(f.soil, c.soil);
    EXPECT_EQ(f.temperature, b.mean);
    EXPECT_EQ(f.precipitation, b.rain);
    EXPECT_EQ(f.humidity, c.rh);
    EXPECT_EQ(f.receiver, c.receiver);
    EXPECT_EQ(f.wind, c.wind);
    EXPECT_EQ(f.watershed, c.basin);
    EXPECT_GE(f.geologicalRisk, 0.);
    EXPECT_LE(f.geologicalRisk, 1.);
    EXPECT_NEAR(f.accessibility, p.terms[4] / .14, 1.e-12);
    EXPECT_EQ(f.flow, c.flow);
    EXPECT_EQ(f.cover == Cover::Ocean, c.ocean);
    EXPECT_TRUE(f.seasonality >= 0 && f.seasonality <= 1);
    if (f.flow > 0.) {
      channel = true;
      EXPECT_GT(f.river, 0.);
      EXPECT_GT(f.water, 0.);
      ASSERT_GE(f.receiver, 0);
      EXPECT_NE(std::ranges::find(p.adjacent, unsigned(f.receiver)),
                p.adjacent.end());
    }
    area += f.area;
  }
  EXPECT_TRUE(channel);
  EXPECT_NEAR(area, 4. * std::numbers::pi * def.radius * def.radius, 4.);
}

TEST(Regions, ScoresAreExplainableAndExclusionsRemainHard) {
  const auto profiles = classifyRegions({}, 3);
  std::set<Id> ids;
  std::set<std::string_view> vetoes;
  bool sameLatitudeVariation = false;
  for (const auto &p : profiles) {
    EXPECT_TRUE(ids.insert(p.id).second);
    EXPECT_EQ(p.version, regionalVersion);
    for (const auto &blend :
         {p.climate, p.geography, p.agroEcology, p.settlement, p.morphology,
          p.culture, p.roads, p.geological, p.industrial, p.ecological})
      checkBlend(blend);
    checkBlend(p.architecture.height);
    checkBlend(p.architecture.footprint);
    for (double crop : p.crops)
      EXPECT_TRUE(crop >= 0. && crop <= 1.);
    EXPECT_EQ(p.agriculture, std::ranges::max(p.crops));
    EXPECT_GT(p.waterPerCapita, 0.);
    EXPECT_GT(p.powerPerCapita, 0.);
    EXPECT_GT(p.drainage, 0.);
    if (!p.excluded.empty()) {
      vetoes.insert(p.excluded);
      EXPECT_EQ(p.suitability, 0.);
      EXPECT_EQ(p.agriculture, 0.);
      EXPECT_EQ(p.capacity, 0u);
      EXPECT_EQ(p.density, 0.);
      continue;
    }
    EXPECT_DOUBLE_EQ(
        p.suitability,
        std::clamp(std::accumulate(p.terms.begin(), p.terms.end(), 0.), 0.,
                   1.));
    const auto &f = p.features;
    EXPECT_EQ(p.capacity, Id(f.area * 1.e-6 * (90. + 150. * f.water) *
                             p.suitability * p.suitability));
    EXPECT_GT(p.density, 0.);
    if (!sameLatitudeVariation)
      for (const auto &other : profiles)
        if (other.excluded.empty() &&
            std::abs(f.latitude - other.features.latitude) < 1.e-12 &&
            std::abs(p.suitability - other.suitability) > .1 &&
            other.culture != p.culture)
          sameLatitudeVariation = true;
  }
  EXPECT_TRUE(sameLatitudeVariation);
  EXPECT_TRUE(vetoes.contains("ocean"));
  EXPECT_TRUE(vetoes.contains("slope"));
  EXPECT_TRUE(vetoes.contains("ice"));
}

TEST(Regions, CrossFaceMorphologyUsesBothSidesExactlyOnce) {
  const auto profiles = classifyRegions({}, 3);
  auto compact = [](const RegionProfile &p) {
    const auto &f = p.features;
    double relief = std::min(1., std::abs(f.curvature) * f.area / 5000.);
    double flat = std::max(0., 1. - f.slope / .15) * (1. - .35 * relief);
    double score = p.suitability * flat;
    double linear = .1 + p.terms[4] / .14 * (f.river + f.coast);
    return score / (score + linear + 1. - p.suitability + 1. - flat);
  };
  unsigned crossings = 0;
  for (const auto &p : profiles) {
    if (p.features.cover == Cover::Ocean)
      continue;
    double sum = 0.;
    unsigned neighbors = 0;
    for (unsigned j : p.adjacent) {
      const auto &q = profiles.at(j);
      if (q.features.cover == Cover::Ocean)
        continue;
      if (q.tile.face != p.tile.face)
        ++crossings;
      sum += compact(q);
      ++neighbors;
    }
    EXPECT_NEAR(p.morphology[0], (1. - .1 * neighbors) * compact(p) + .1 * sum,
                1.e-12);
  }
  EXPECT_GT(crossings, 0u);
}

TEST(Regions, WorldIdentityAndGridBounds) {
  planet::Definition def;
  const auto first = classifyRegions(def, 1);
  const auto again = classifyRegions(def, 1);
  ++def.id;
  const auto renamed = classifyRegions(def, 1);
  ++def.seed;
  const auto other = classifyRegions(def, 1);
  unsigned differences = 0;
  for (size_t i = 0; i < first.size(); ++i) {
    EXPECT_EQ(first[i].id, again.at(i).id);
    EXPECT_EQ(first[i].terms, again.at(i).terms);
    EXPECT_NE(first[i].id, renamed.at(i).id);
    EXPECT_EQ(first[i].terms, renamed.at(i).terms);
    EXPECT_NE(renamed.at(i).id, other.at(i).id);
    differences += first[i].climate != other.at(i).climate;
  }
  EXPECT_GT(differences, 0u);
  EXPECT_THROW(classifyRegions(def, 0), std::invalid_argument);
  EXPECT_THROW(classifyRegions(def, 7), std::invalid_argument);
  def.radius = std::numeric_limits<double>::quiet_NaN();
  EXPECT_THROW(classifyRegions(def, 2), std::invalid_argument);
}
} // namespace
} // namespace omg::city
