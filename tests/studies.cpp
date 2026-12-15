#include "engine/settlement/scenarios.hpp"
#include "engine/settlement/stream.hpp"
#include "tools/inspector.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>
#include <sstream>
namespace omg::city {
TEST(Studies, FixedTilesAreActualPlanetarySamples) {
  std::set<std::string_view> seen;
  for (auto &s : studies) {
    SCOPED_TRACE(s.key);
    EXPECT_TRUE(seen.insert(s.key).second);
    auto p = planSettlements(study(s.key).config());
    auto &r = p.regions.at(s.region);
    auto &a = p.policies.at(s.region);
    EXPECT_EQ(a.identity, s.identity);
    EXPECT_GT(a.confidence, 0.);
    EXPECT_NE(a.levels.back().id, 0u);
    EXPECT_EQ(r.excluded.empty(), s.key != "polar");
    if (s.key == "polar") {
      EXPECT_EQ(r.features.cover, Cover::Ice);
    }
    if (s.key == "gx-valley") {
      EXPECT_GT(r.features.river, .5);
    }
    if (s.key == "north") {
      EXPECT_GT(r.features.slope, .08);
    }
    if (s.key == "xiangzhou") {
      EXPECT_GT(r.features.coast, .2);
    }
    if (s.key == "tropical") {
      EXPECT_GT(r.features.temperature, 295.);
    }
  }
  EXPECT_EQ(seen.size(), 14u);
  EXPECT_THROW(study("bad"), std::invalid_argument);
  GlobalConfig c;
  c.identities[1536] = Identity::Delta;
  EXPECT_THROW(planSettlements(c), std::invalid_argument);
}
} // namespace omg::city
namespace omg::city {
TEST(Studies, RouteSectionsAreOnTheSelectedLink) {
  for (auto key : {"pass", "crossing"}) {
    auto &s = study(key);
    auto p = planSettlements(s.config());
    auto c = localStudy(s, p);
    ASSERT_TRUE(c.region->alignment);
    auto &path = *c.region->alignment;
    EXPECT_GT(c.key(), 0u);
    EXPECT_GT(path.meters, 500.);
    EXPECT_FALSE(path.structures.empty());
    EXPECT_LE(path.grade, .1);
    EXPECT_LT(path.cost, path.surfaceCost);
    EXPECT_NEAR(path.cost, std::min(path.bridgeCost, path.tunnelCost), 1.e-7);
  }
}
} // namespace omg::city

namespace omg::city {
TEST(Studies, ShoreHasUsableLandAndActiveWaterfront) {
  auto &s = study("xiangzhou");
  auto p = planSettlements(s.config());
  Request r{};
  r.config = localStudy(s, p);
  r.deferPavement = true;
  auto x = generate(r);
  ASSERT_TRUE(x.grid);
  bool sea = false;
  for (unsigned i = 0; i < x.grid->side() * x.grid->side(); ++i)
    sea |= x.grid->at(i).water >= .5;
  EXPECT_TRUE(sea);
  EXPECT_TRUE(std::ranges::contains(x.zones, "waterfront greenway",
                                    &LocalZone::subtype));
  EXPECT_TRUE(
      std::ranges::contains(x.zones, Land::Commercial, &LocalZone::use));
  EXPECT_TRUE(
      std::ranges::any_of(x.buildings, [](auto &b) { return b.floors >= 12; }));
  EXPECT_TRUE(
      std::ranges::any_of(x.buildings, [](auto &b) { return b.floors <= 4; }));
  EXPECT_GT(x.residents, 0u);
  EXPECT_EQ(x.residents + x.offsite, r.config.region->residents);
}
TEST(Studies, FactoryCommissioningOnRealServices) {
  auto &s = study("manufacturing");
  auto p = planSettlements(s.config());
  Request r{};
  r.config = localStudy(s, p);
  r.deferPavement = true;
  auto x = generate(r);
  EXPECT_TRUE(std::ranges::any_of(x.plants, &Plant::operational));
  for (auto &plant : x.plants) {
    EXPECT_TRUE(
        std::ranges::contains(x.buildings, plant.building, &Building::id));
    EXPECT_TRUE(std::ranges::contains(x.zones, plant.zone, &LocalZone::id));
    EXPECT_EQ(plant.operational, plant.reason.empty());
  }
}
} // namespace omg::city

namespace omg::city {
TEST(Studies, InspectorRejectsMissingAgronomy) {
  GlobalConfig cfg;
  cfg.level = 1;
  auto plan = planSettlements(cfg);
  plan.agriculture.clear();
  std::ostringstream out;
  EXPECT_THROW(inspect(out, plan), std::invalid_argument);
}
} // namespace omg::city
