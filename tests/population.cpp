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
    if (a.parent) {
      EXPECT_TRUE(ids.contains(a.parent));
    }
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
  auto blend = p.sample(q->up);
  EXPECT_EQ(r.config.region->architecture.shade, blend.architecture.shade);
  EXPECT_EQ(r.config.region->zoning.demand.housing, blend.demand.housing);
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

namespace omg::city {
TEST(Population, DetachedFarmCannotOverlapUrbanSurvey) {
  auto p = planSettlements();
  Request local{}, farm{};
  local.config = p.local(13006257702052485203ULL);
  farm.config = p.landscape(1377);
  ASSERT_TRUE(local.config.region->farmReserve);
  EXPECT_EQ(*local.config.region->farmReserve, farm.config.anchor);
  local.deferPavement = true;
  auto a = generate(local), b = generate(farm);
  ASSERT_FALSE(a.buildings.empty());
  ASSERT_FALSE(b.fields.empty());
  auto dist = planet::arcDistance(a.site.candidates.at(*a.site.chosen).up,
                                  farm.config.anchor, p.config.world.radius);
  EXPECT_GT(dist, 1.42 * (a.grid->extent() + b.grid->extent()));
}
} // namespace omg::city

namespace omg::city {
TEST(Population, PolicyTransitionsBlendContinuouslyWithoutChangingOwnership) {
  auto p = planSettlements(study("delta").config());
  auto i = study("delta").region;
  auto j = p.regions.at(i).adjacent.front();
  auto a = p.regions[i].up, b = p.regions[j].up;
  auto left = p.sample(glm::mix(a, b, .49999999));
  auto right = p.sample(glm::mix(a, b, .50000001));
  EXPECT_NEAR(left.architecture.coastal, right.architecture.coastal, 1.e-6);
  EXPECT_NEAR(left.demand.commerce, right.demand.commerce, 1.e-6);
  EXPECT_NEAR(p.sample(a).demand.commerce, p.policies[i].demand.commerce,
              1.e-8);
  EXPECT_NE(p.policies[i].levels.back().id, p.policies[j].levels.back().id);
}
} // namespace omg::city
