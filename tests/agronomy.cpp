#include "engine/settlement/agronomy.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>

namespace omg::city {
namespace {
Features warmPlain() {
  Features f;
  f.temperature = 298.15;
  f.humidity = .7;
  f.water = .72;
  f.precipitation = 4.;
  f.summerRain = 4.5;
  f.winterRain = 1.;
  f.evaporation = 2.;
  f.vegetation = .55;
  f.elevation = 140.;
  f.moisture = .71;
  f.depth = .44;
  f.soil = env::Soil::clay;
  f.drainage = .49;
  f.nutrients = .7;
  f.cover = Cover::Grass;
  return f;
}
TEST(Agronomy, PerCropRequirementsDriveHeatAndSoilResponse) {
  auto f = warmPlain();
  auto a = agronomy(f);
  EXPECT_NEAR(a.degreeDays, 7300., 1.e-8);
  EXPECT_NEAR(a.frostFree, 365., 1.e-8);
  EXPECT_EQ(a.scores[unsigned(Crop::Rice)], std::ranges::max(a.scores));
  std::set<std::string_view> labels;
  for (unsigned i = 0; i < a.scores.size(); ++i) {
    auto &n = needs(Crop(i));
    EXPECT_TRUE(labels.insert(name(Crop(i))).second);
    EXPECT_GT(dailyWater(Crop(i)), 0.);
    EXPECT_GT(n.harvestDays, 0u);
    EXPECT_LT(n.harvestDays, n.growingDays);
    EXPECT_GT(a.scores[i], 0.);
    EXPECT_LE(a.scores[i], 1.);
  }
  auto cool = f;
  cool.temperature = 284.;
  cool.seasonality = .6;
  auto b = agronomy(cool);
  EXPECT_LT(b.degreeDays, a.degreeDays);
  EXPECT_LT(b.frostFree, a.frostFree);
  EXPECT_LT(b.scores[unsigned(Crop::Sugarcane)],
            a.scores[unsigned(Crop::Sugarcane)]);
  EXPECT_GT(b.scores[unsigned(Crop::Barley)], a.scores[unsigned(Crop::Barley)]);
  auto rocky = f;
  rocky.soil = env::Soil::rocky;
  rocky.drainage = .96;
  rocky.depth = .08;
  EXPECT_LT(agronomy(rocky).scores[unsigned(Crop::Rice)],
            a.scores[unsigned(Crop::Rice)]);
  f.slope = .08;
  auto hill = agronomy(f);
  EXPECT_EQ(hill.scores[unsigned(Crop::Rice)], 0.);
  EXPECT_GT(hill.scores[unsigned(Crop::Tea)], 0.);
  f.slope = .35;
  EXPECT_EQ(agronomy(f).scores, Scores{});
}
TEST(Agronomy, SeasonalSupplyAndUnusableSites) {
  auto f = warmPlain();
  f.water = .08;
  f.moisture = .17;
  f.precipitation = .6;
  f.summerRain = 0.;
  f.winterRain = 3.;
  auto winter = agronomy(f);
  std::swap(f.summerRain, f.winterRain);
  auto summer = agronomy(f);
  EXPECT_GT(summer.rainfall, winter.rainfall);
  EXPECT_GT(summer.scores[unsigned(Crop::Rice)],
            winter.scores[unsigned(Crop::Rice)]);
  f.evaporation = 10.;
  auto hot = agronomy(f);
  EXPECT_GT(hot.evapotranspiration, summer.evapotranspiration);
  EXPECT_LT(hot.scores[unsigned(Crop::Rice)],
            summer.scores[unsigned(Crop::Rice)]);
  for (auto c : {Cover::Ocean, Cover::Wetland, Cover::Ice}) {
    f = warmPlain();
    f.cover = c;
    EXPECT_EQ(agronomy(f).scores, Scores{});
  }
  f = warmPlain();
  f.flood = .8;
  EXPECT_EQ(agronomy(f).scores, Scores{});
  f = warmPlain();
  f.temperature = 247.;
  auto polar = agronomy(f);
  EXPECT_EQ(polar.frostFree, 0.);
  EXPECT_EQ(polar.degreeDays, 0.);
  EXPECT_EQ(polar.scores, Scores{});
  f = warmPlain();
  f.humidity = NAN;
  EXPECT_THROW(agronomy(f), std::invalid_argument);
  f = warmPlain();
  f.wind.z = INFINITY;
  EXPECT_THROW(agronomy(f), std::invalid_argument);
  f = warmPlain();
  f.soil = static_cast<env::Soil>(-1);
  EXPECT_THROW(agronomy(f), std::invalid_argument);
  EXPECT_THROW(name(Crop::Count), std::out_of_range);
}
TEST(Agronomy, ReplayAcrossPlanetRegions) {
  auto profiles = classifyRegions({}, 4);
  std::vector<Scores> scores;
  std::set<unsigned> winners;
  for (auto &p : profiles) {
    auto &s = scores.emplace_back(agronomy(p.features).scores);
    for (auto v : s)
      EXPECT_TRUE(v >= 0 && v <= 1);
    if (p.excluded.empty()) {
      auto winner = std::ranges::max_element(s);
      if (*winner > 0)
        winners.insert(unsigned(winner - s.begin()));
    }
  }
  EXPECT_GE(winners.size(), 5u);
  for (size_t i = profiles.size(); i > 0; --i)
    EXPECT_EQ(agronomy(profiles[i - 1].features).scores, scores[i - 1]);
}
} // namespace
} // namespace omg::city
