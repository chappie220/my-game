#include "engine/settlement/zoning.hpp"
#include "engine/settlement/roads.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>
namespace omg::city {
namespace {
Ground level(Point) {
  Ground g;
  g.height = 30;
  return g;
}
Graph streets() {
  Graph g;
  for (unsigned i = 0; i < 49; ++i) {
    g.nodes.push_back(
        {i + 1, Point(80. * (i % 7) - 240., 80. * (i / 7) - 240.)});
    auto edge = [&](unsigned j, Road r) {
      g.edges.push_back({100 + g.edges.size(),
                         j,
                         i,
                         r,
                         12.,
                         .1,
                         {g.nodes[j].p, g.nodes[i].p}});
    };
    if (i % 7)
      edge(i - 1, Road::Collector);
    if (i >= 7)
      edge(i - 7, i % 7 == 3 ? Road::Arterial : Road::Local);
  }
  return g;
}
struct Fixture {
  Graph g = streets();
  Layout l;
  Designation d;
  Blocks b;
  Fixture() {
    l.kind = Kind::Urban;
    l.spacing = 80.;
    l.rings = 3;
    l.architecture = Architecture{.5, .5, .5, {.3, .4, .3}, {.3, .4, .3}};
    d = {700, {.85, .12, .9, .72, .58, .75, .21}, .13, .15, .12, .08, .72, .64,
         .61};
    b = polygonize(l, g);
    planNeighborhoods(l, g, b, level);
  }
};
TEST(Zoning, SeparationWorksOnContainmentAndCrossing) {
  Polygon a{{-2, -1}, {2, -1}, {2, 1}, {-2, 1}},
      b{{-1, -2}, {1, -2}, {1, 2}, {-1, 2}};
  EXPECT_DOUBLE_EQ(separation(a, b), 0.);
  for (auto &v : b)
    v *= .25;
  EXPECT_DOUBLE_EQ(separation(a, b), 0.);
  for (auto &v : b)
    v.x += 4;
  EXPECT_DOUBLE_EQ(separation(a, b), 1.75);
  EXPECT_DOUBLE_EQ(separation(b, a), 1.75);
  Compatibility m;
  EXPECT_THROW(m.set(Land::Urban, Land::Industrial, -1.),
               std::invalid_argument);
  EXPECT_THROW(separation(a, {}), std::invalid_argument);
}
TEST(Zoning, FreightAccessAndReversedInput) {
  Fixture x;
  ASSERT_EQ(x.b.blocks.size(), 36u);
  auto reversed = x.b;
  std::ranges::reverse(reversed.blocks);
  auto zones = zoneBlocks(x.l, x.g, x.b, level, x.d);
  auto replay = zoneBlocks(x.l, x.g, reversed, level, x.d);
  std::set<Id> ids;
  std::set<Land> uses;
  unsigned buffered = 0;
  ASSERT_EQ(zones.size(), replay.size());
  for (unsigned i = 0; i < zones.size(); ++i) {
    auto &z = zones[i];
    EXPECT_TRUE(ids.insert(z.id).second);
    EXPECT_EQ(z.parent, x.d.parent);
    EXPECT_EQ(z.id, replay[i].id);
    EXPECT_EQ(z.use, replay[i].use);
    EXPECT_EQ(z.boundary, replay[i].boundary);
    EXPECT_FALSE(z.reason.empty());
    uses.insert(z.use);
    if (z.constraint) {
      EXPECT_GE(z.buffer, 25.);
      EXPECT_EQ(z.use, Land::Green);
      ++buffered;
    }
    if (z.use == Land::Industrial)
      for (auto &other : zones) {
        auto min = Compatibility{}.distance(Land::Industrial, other.use);
        EXPECT_GE(separation(z.boundary, other.boundary), min);
      }
  }
  EXPECT_GT(buffered, 0u);
  for (auto use : {Land::Urban, Land::Commercial, Land::Green, Land::Civic,
                   Land::Industrial, Land::Suburban})
    EXPECT_TRUE(uses.contains(use));
  auto lots = subdivide(x.l, x.g, x.b, level);
  auto buildings = construct(x.l, lots, level);
  bool factory = false;
  for (auto &b : buildings) {
    auto p = std::ranges::find(lots, b.parcel, &Parcel::id);
    ASSERT_NE(p, lots.end());
    auto z = std::ranges::find(zones, p->block, &LocalZone::block);
    ASSERT_NE(z, zones.end());
    EXPECT_NE(z->use, Land::Green);
    EXPECT_EQ(z->use == Land::Industrial, b.use == Use::Factory);
    if (z->use == Land::Commercial) {
      EXPECT_TRUE(b.use == Use::Shop || b.use == Use::Office);
    }
    if (z->use == Land::Civic) {
      EXPECT_EQ(b.use, Use::Civic);
    }
    if (b.use == Use::Factory) {
      factory = true;
      auto &e = x.g.edges.at(p->edge);
      EXPECT_TRUE(e.road == Road::Arterial || e.road == Road::Collector);
      EXPECT_FALSE(navigate(x.g, 0, e.a, Mode::Vehicle).nodes.empty());
    }
  }
  EXPECT_TRUE(factory);
}
TEST(Zoning, AccessEnergyWaterAndConservationVetoes) {
  for (int i = 0; i < 4; ++i) {
    Fixture x;
    if (i == 0)
      for (auto &e : x.g.edges)
        e.road = Road::Local;
    if (i == 1)
      x.d.energy = .05;
    if (i == 2)
      x.d.water = .01;
    if (i == 3)
      x.d.demand.protection = 1.;
    auto zones = zoneBlocks(x.l, x.g, x.b, level, x.d);
    EXPECT_FALSE(
        std::ranges::contains(zones, Land::Industrial, &LocalZone::use));
    if (i == 3) {
      EXPECT_TRUE(std::ranges::all_of(
          zones, [](auto &z) { return z.use == Land::Protected; }));
    }
  }
}
TEST(Zoning, AnImpossibleSetbackVetoesIndustryRatherThanHousing) {
  Fixture x;
  Compatibility matrix;
  for (auto use : {Land::Urban, Land::Suburban})
    matrix.set(use, Land::Industrial, 1000.);
  auto zones = zoneBlocks(x.l, x.g, x.b, level, x.d, matrix);
  EXPECT_FALSE(std::ranges::contains(zones, Land::Industrial, &LocalZone::use));
  EXPECT_TRUE(std::ranges::contains(zones, Land::Urban, &LocalZone::use));
}
TEST(Zoning, ConfigurableFloodAndIndustrialBuffers) {
  Fixture x;
  Compatibility matrix;
  matrix.set(Land::Industrial, Land::Urban, 92.);
  matrix.set(Land::Industrial, Land::Suburban, 92.);
  EXPECT_DOUBLE_EQ(matrix.distance(Land::Urban, Land::Industrial), 92.);
  auto zones = zoneBlocks(
      x.l, x.g, x.b,
      [](Point p) {
        auto g = level(p);
        if (p.x < -170)
          g.river = .8;
        return g;
      },
      x.d, matrix);
  EXPECT_TRUE(std::ranges::contains(zones, Land::Water, &LocalZone::use));
  EXPECT_TRUE(std::ranges::contains(zones, Land::Industrial, &LocalZone::use));
  EXPECT_TRUE(std::ranges::contains(zones, Land::Urban, &LocalZone::use));
  for (auto &z : zones)
    if (z.use == Land::Industrial) {
      for (auto &other : zones)
        EXPECT_GE(separation(z.boundary, other.boundary),
                  matrix.distance(z.use, other.use));
    }
}
} // namespace
} // namespace omg::city
