#include "engine/settlement/global.hpp"
#include <gtest/gtest.h>
#include <set>
namespace omg::city {
TEST(Planning, GreatCircleZonesCoverEveryCellAndConserveBudgets) {
  auto p = planSettlements();
  std::set<Id> ids;
  std::set<Land> uses;
  for (unsigned i = 0; i < p.land.size(); ++i) {
    auto &l = p.land[i];
    auto &r = p.regions[i];
    double sum = 0.;
    for (auto &z : l.zones) {
      SCOPED_TRACE(i);
      EXPECT_TRUE(ids.insert(z.id).second);
      EXPECT_EQ(z.parent, p.policies[i].levels.back().id);
      EXPECT_FALSE(z.reason.empty());
      EXPECT_GT(z.area, 0.);
      for (auto v : z.boundary)
        EXPECT_NEAR(glm::length(v), 1., 1.e-12);
      EXPECT_NEAR(sphericalArea(z.boundary) * p.config.world.radius *
                      p.config.world.radius,
                  z.area, r.features.area * 1.e-10);
      sum += z.area;
      uses.insert(z.use);
    }
    EXPECT_NEAR(sum, r.features.area, r.features.area * 1.e-10);
    EXPECT_NEAR(l.area(Land::Agriculture), l.farmland,
                r.features.area * 1.e-10);
    EXPECT_NEAR(l.area(Land::Industrial) + l.area(Land::Green) +
                    l.area(Land::Urban) + l.area(Land::Suburban) +
                    l.area(Land::Civic) + l.area(Land::Commercial),
                l.urban, r.features.area * 1.e-10);
    if (!r.excluded.empty()) {
      EXPECT_EQ(l.area(Land::Industrial), 0.);
    }
  }
  for (auto use :
       {Land::Green, Land::Civic, Land::Industrial, Land::Commercial,
        Land::Agriculture, Land::Protected, Land::Water, Land::Glacier})
    EXPECT_TRUE(uses.contains(use));
}
} // namespace omg::city

#include "engine/settlement/scenarios.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
namespace omg::city {
TEST(Planning, CompositionPrecedesSingleBlockProjection) {
  const auto &s = study("manufacturing");
  auto p = planSettlements(s.config());
  auto c = std::ranges::find(p.centers, s.region, &Center::region);
  ASSERT_NE(c, p.centers.end());
  Request r{};
  r.config = p.local(c->id);
  r.layers = Lots | Buildings | Neighborhoods;
  auto all = generate(r);
  ASSERT_FALSE(all.zones.empty());
  EXPECT_EQ(all.zones.size(), all.blocks.blocks.size());
  std::set<Land> uses;
  for (auto &z : all.zones) {
    uses.insert(z.use);
    EXPECT_GT(z.area, 0.);
    EXPECT_FALSE(z.reason.empty());
    EXPECT_EQ(z.parent, p.policies[s.region].levels.back().id);
  }
  EXPECT_TRUE(uses.contains(Land::Green));
  EXPECT_TRUE(uses.contains(Land::Industrial));
  auto &z = all.zones.front();
  r.block = z.block;
  auto one = generate(r);
  ASSERT_EQ(one.zones.size(), 1u);
  EXPECT_EQ(one.zones.front().id, z.id);
  EXPECT_EQ(one.zones.front().boundary, z.boundary);
}
} // namespace omg::city
