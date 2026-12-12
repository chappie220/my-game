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
namespace omg::city {
TEST(Population, StandaloneFarmConservesRechargeAndKeepsItsMargins) {
  auto p = planSettlements();
  auto i = study("tropical").region;
  Request r{};
  r.config = p.landscape(i);
  r.layers = Streets | Lots;
  auto s = generate(r);
  ASSERT_TRUE(s.graph.edges.empty());
  ASSERT_FALSE(s.fields.empty());
  std::set<Id> ids;
  double delivered = 0;
  bool contour = false;
  for (auto &f : s.fields) {
    EXPECT_NE(f.farm, 0u);
    EXPECT_TRUE(ids.insert(f.id).second);
    EXPECT_GE(f.boundary.size(), 3u);
    contour |= f.boundary.size() > 4;
    double area = 0.;
    auto prev = f.boundary.back();
    for (auto q : f.boundary) {
      area += (prev.x * q.y - prev.y * q.x) * .5;
      auto g = (*s.grid)(q);
      EXPECT_LT(g.river, .5);
      EXPECT_LE(g.slope, .12);
      prev = q;
    }
    EXPECT_NEAR(area, f.area, 1.e-6);
    delivered += f.irrigation;
  }
  EXPECT_TRUE(contour);
  EXPECT_NEAR(delivered, s.irrigation.delivered, 1.e-6);
  EXPECT_LE(delivered, r.config.region->farming.supply);
  auto key = r.key();
  r.config.region->farming.supply = 0;
  EXPECT_NE(key, r.key());
  EXPECT_EQ(generate(r).irrigation.delivered, 0.);
}
} // namespace omg::city
