#include "engine/settlement/access.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>

namespace omg::city {
namespace {
TEST(Access, OneBoundaryPerCorridorAndControlledAccess) {
  auto p = planSettlements();
  auto n = buildAccess(p);
  std::vector<unsigned> degree(n.nodes.size());
  std::set<AccessKind> kinds;
  for (auto &e : n.links) {
    ++degree[e.a];
    ++degree[e.b];
    EXPECT_GT(e.meters, 0.);
    EXPECT_GT(e.cost, 0.);
    for (auto i : {e.a, e.b}) {
      auto k = n.nodes[i].kind;
      if (k == AccessKind::Interchange || k == AccessKind::Toll) {
        EXPECT_TRUE(e.ramp || standard(e.road).controlled);
      }
      if (standard(e.road).controlled) {
        EXPECT_TRUE(k == AccessKind::Interchange || k == AccessKind::Boundary);
      }
    }
  }
  for (auto &v : n.nodes)
    kinds.insert(v.kind);
  for (auto k : {AccessKind::Boundary, AccessKind::Interchange,
                 AccessKind::Service, AccessKind::Rest, AccessKind::Toll})
    EXPECT_TRUE(kinds.contains(k));
  unsigned ports = 0, seams = 0;
  for (unsigned i = 0; i < n.nodes.size(); ++i)
    if (n.nodes[i].kind == AccessKind::Boundary) {
      ++ports;
      EXPECT_EQ(degree[i], 2u);
      auto it = std::ranges::find_if(p.transport.corridors, [&](auto &e) {
        return derive(e.id, 821) == n.nodes[i].id;
      });
      ASSERT_NE(it, p.transport.corridors.end());
      auto &a = p.regions[it->a], &b = p.regions[it->b];
      seams += a.tile.face != b.tile.face;
      for (auto r : {&a, &b})
        EXPECT_EQ(planet::locate(glm::mix(n.nodes[i].up, r->up, 1.e-5),
                                 p.config.level),
                  r->tile);
    }
  EXPECT_EQ(ports, p.transport.corridors.size());
  EXPECT_GT(seams, 0u);
  auto rest = std::ranges::find(n.nodes, AccessKind::Rest, &AccessNode::kind);
  ASSERT_NE(rest, n.nodes.end());
  auto edge = std::ranges::find(n.links, unsigned(rest - n.nodes.begin()),
                                &AccessLink::b);
  ASSERT_NE(edge, n.links.end());
  EXPECT_FALSE(n.route(n.nodes[edge->a].id, rest->id).edges.empty());
  EXPECT_TRUE(
      n.route(n.nodes[edge->a].id, rest->id, Mode::Pedestrian).edges.empty());
  std::ranges::reverse(p.places);
  std::ranges::reverse(p.centers);
  std::ranges::reverse(p.transport.corridors);
  for (auto &e : p.transport.corridors)
    std::swap(e.a, e.b);
  auto b = buildAccess(p);
  ASSERT_EQ(n.nodes.size(), b.nodes.size());
  ASSERT_EQ(n.links.size(), b.links.size());
  for (unsigned i = 0; i < n.nodes.size(); ++i) {
    EXPECT_EQ(n.nodes[i].id, b.nodes[i].id);
    EXPECT_EQ(n.nodes[i].up, b.nodes[i].up);
  }
  for (unsigned i = 0; i < n.links.size(); ++i) {
    EXPECT_EQ(n.links[i].id, b.links[i].id);
    EXPECT_EQ(n.links[i].cost, b.links[i].cost);
  }
}

TEST(Access, StreetGatewayToFarmAndFailureRollback) {
  auto p = planSettlements();
  auto n = buildAccess(p);
  auto farm =
      std::ranges::find(p.places, SettlementType::Farmstead, &Place::type);
  ASSERT_NE(farm, p.places.end());
  auto hub = std::ranges::find(p.centers, farm->region, &Center::region);
  ASSERT_NE(hub, p.centers.end());
  Request r{};
  r.config = p.local(farm->id);
  r.layers = Streets;
  r.deferPavement = true;
  auto s = generate(r);
  ASSERT_TRUE(s.site.chosen);
  auto up = s.site.candidates[*s.site.chosen].up;
  auto gate = n.attach(farm->id, s.graph, up);
  auto before = n.nodes.size();
  auto count = n.links.size();
  EXPECT_THROW(n.attach(farm->id, s.graph, up), std::invalid_argument);
  EXPECT_EQ(before, n.nodes.size());
  EXPECT_EQ(count, n.links.size());
  auto route = n.route(gate, hub->id);
  ASSERT_GT(route.edges.size(), 1u);
  EXPECT_TRUE(std::ranges::any_of(route.edges, [&](auto i) {
    return n.links[i].road == RoadClass::Agricultural;
  }));
  EXPECT_EQ(n.nodes[route.nodes.front()].id, gate);
  EXPECT_EQ(n.nodes[route.nodes.back()].id, hub->id);
  EXPECT_TRUE(std::isfinite(route.seconds));
  EXPECT_GT(route.seconds, 0.);
}

TEST(Access, MalformedStreetCanBeRetriedAndPathsStayPedestrian) {
  auto p = planSettlements({{}, 2});
  auto n = buildAccess(p);
  auto hub = p.centers.front();
  auto up = p.regions[hub.region].up;
  Graph g;
  g.nodes = {{201, {0, 0}}, {202, {30, 0}}, {203, {30, 25}}};
  g.edges = {{301, 0, 1, Road::Local, 8, .12, {{0, 0}, {30, 0}}},
             {302, 1, 2, Road::Path, 3, .09, {{30, 0}, {30, 20}}}};
  EXPECT_THROW(n.attach(hub.id, g, up), std::invalid_argument);
  g.edges.back().line.back() = g.nodes.back().p;
  EXPECT_EQ(n.attach(hub.id, g, up), 202u);
  EXPECT_TRUE(n.route(hub.id, 203).edges.empty());
  auto walk = n.route(hub.id, 203, Mode::Pedestrian);
  ASSERT_EQ(walk.edges.size(), 2u);
  EXPECT_EQ(n.links[walk.edges.back()].road, RoadClass::Pedestrian);
}

TEST(Access, RealPortsRampsAndTrunksHaveDryLandings) {
  // Centre-chord checks alone missed tidal inlets under the actual exits.
  for (unsigned seed : {2, 3, 4, 5}) {
    SCOPED_TRACE(seed);
    GlobalConfig cfg;
    cfg.world.seed = seed;
    auto p = planSettlements(cfg);
    auto n = buildAccess(p);
    EXPECT_EQ(
        std::ranges::count(n.nodes, AccessKind::Boundary, &AccessNode::kind),
        std::ssize(p.transport.corridors));
    for (auto &e : n.links) {
      if (!e.corridor && !e.ramp)
        continue;
      for (int j = 0; j <= 4; ++j) {
        auto up =
            glm::normalize(glm::mix(n.nodes[e.a].up, n.nodes[e.b].up, j * .25));
        auto point = planet::sample(cfg.world, up);
        ASSERT_LT(point.water, .5) << e.id;
        ASSERT_LT(point.ice, .65) << e.id;
      }
    }
  }
}

TEST(Access, NoFootOrUncontrolledShortcutsAcrossMotorway) {
  GlobalPlan plan;
  for (unsigned i = 0; i < 2; ++i) {
    RegionProfile r{};
    r.id = 10 + i;
    r.tile = {0, 2, i, 1};
    r.up = planet::direction(r.tile);
    plan.regions.push_back(r);
    plan.centers.push_back({100 + i, i, 2000000});
  }
  plan.transport.corridors.push_back({911, 0, 1, Road::Highway, 1000, 1100});
  auto g = buildAccess(plan);
  auto p = g.route(100, 101);
  ASSERT_FALSE(p.edges.empty());
  EXPECT_TRUE(g.links[p.edges.front()].ramp);
  EXPECT_TRUE(g.links[p.edges.back()].ramp);
  EXPECT_TRUE(g.route(100, 101, Mode::Pedestrian).nodes.empty());
  EXPECT_THROW(g.route(101, 102), std::out_of_range);
  plan.transport.corridors.clear();
  EXPECT_TRUE(buildAccess(plan).route(100, 101).nodes.empty());
}
} // namespace
} // namespace omg::city
