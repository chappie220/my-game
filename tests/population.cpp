#include "engine/planet/coordinates.hpp"
#include "engine/settlement/scenarios.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>
namespace omg::city {
TEST(Population, CatchmentsConservePeopleAndSupportSatelliteLoading) {
  auto p = planSettlements();
  std::set<Id> ids;
  std::set<SettlementType> sizes;
  std::set<Function> jobs;
  std::vector<Id> sum(p.regions.size());
  for (auto &a : p.places) {
    ASSERT_TRUE(ids.insert(a.id).second);
    if (a.parent)
      EXPECT_TRUE(ids.contains(a.parent));
    sum[a.region] += a.residents;
    EXPECT_LE(a.jobs, a.residents);
    EXPECT_GE(3 * a.homes, a.residents);
    EXPECT_EQ(planet::locate(a.up, p.config.level), p.regions[a.region].tile);
    sizes.insert(a.type);
    jobs.insert(a.role);
  }
  EXPECT_EQ(sizes.size(), 9u);
  EXPECT_EQ(jobs.size(), 5u);
  for (auto &c : p.centers)
    EXPECT_EQ(sum[c.region], c.population);
  auto q = std::ranges::find(p.places, SettlementType::Farmstead, &Place::type);
  ASSERT_NE(q, p.places.end());
  Request r{};
  r.config = p.local(q->id);
  EXPECT_EQ(r.config.anchor, q->up);
  EXPECT_EQ(r.config.kind, Kind::Farm);
  r.layers = Neighborhoods | Lots | Buildings;
  auto s = generate(r);
  ASSERT_TRUE(s.site.chosen);
  EXPECT_LE(s.site.layout.population, q->residents);
  EXPECT_FALSE(s.buildings.empty());
}
TEST(Population, IceStaysUninhabitedThroughAllLayers) {
  auto &test = study("polar");
  auto p = planSettlements(test.config());
  Request r{};
  r.config = p.landscape(test.region);
  auto s = generate(r);
  ASSERT_TRUE(s.site.chosen);
  EXPECT_TRUE(s.grid);
  EXPECT_TRUE(s.graph.edges.empty());
  EXPECT_TRUE(s.buildings.empty());
  EXPECT_TRUE(s.fields.empty());
  EXPECT_EQ(s.site.layout.population, 0u);
}
} // namespace omg::city
