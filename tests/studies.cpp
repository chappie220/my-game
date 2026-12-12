#include "engine/settlement/scenarios.hpp"
#include <gtest/gtest.h>
#include <set>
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
    if (s.key == "polar")
      EXPECT_EQ(r.features.cover, Cover::Ice);
    if (s.key == "gx-valley")
      EXPECT_GT(r.features.river, .5);
    if (s.key == "north")
      EXPECT_GT(r.features.slope, .08);
    if (s.key == "xiangzhou")
      EXPECT_GT(r.features.coast, .2);
    if (s.key == "tropical")
      EXPECT_GT(r.features.temperature, 295.);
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
  }
}
} // namespace omg::city
