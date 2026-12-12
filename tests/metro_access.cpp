#include "engine/settlement/access.hpp"
#include "engine/settlement/metro/plan.hpp"
#include <algorithm>
#include <gtest/gtest.h>

namespace omg::city {
namespace {
namespace m = metro;

TEST(MetroAccess, FailedStreetImportKeepsTheOriginalNetworkUsable) {
  GlobalConfig cfg;
  cfg.level = 2;
  cfg.population = 750000;
  auto world = planSettlements(cfg);
  auto graph = buildAccess(world);
  auto p = m::plan(world, world.centers.at(0).id, {14., 20., 60.});
  auto count = graph.nodes.size(), roads = graph.links.size();
  auto unchanged = [&] {
    EXPECT_EQ(graph.nodes.size(), count);
    EXPECT_EQ(graph.links.size(), roads);
    EXPECT_EQ(graph.route(p.place.id, p.place.id).seconds, 0.);
  };
  for (auto key : {&p.source, &p.profile, &p.id, &p.world.seed}) {
    *key ^= 1;
    EXPECT_THROW(graph.attach(p), std::invalid_argument);
    *key ^= 1;
    unchanged();
  }
  p.frame.origin.x += 1.;
  EXPECT_THROW(graph.attach(p), std::invalid_argument);
  p.frame =
      planet::Tangent::at(planet::unitDirection(p.place.up) * graph.radius);
  auto &last = p.streets.back();
  auto saved = last;
  last.b = unsigned(p.nodes.size());
  EXPECT_THROW(graph.attach(p), std::out_of_range);
  unchanged();
  last = saved;
  last.kind = m::StreetClass::MetropolitanExpressway;
  EXPECT_THROW(graph.attach(p), std::invalid_argument);
  unchanged();
  last = saved;
  last.id = graph.nodes.front().id;
  EXPECT_THROW(graph.attach(p), std::invalid_argument);
  unchanged();
  last = saved;
  auto &junction = p.nodes[last.b];
  auto height = junction.elevation;
  junction.elevation += 10000.;
  EXPECT_THROW(graph.attach(p), std::invalid_argument);
  junction.elevation = height;
  auto &owner = p.cells[last.cell];
  owner.terrain = m::GroundType::Preserve;
  EXPECT_THROW(graph.attach(p), std::invalid_argument);
  owner.terrain = m::GroundType::Land;
  p.nodes.push_back({777, {1., 1.}, 10., p.core});
  EXPECT_THROW(graph.attach(p), std::invalid_argument);
  p.nodes.pop_back();
  unchanged();

  auto gate = graph.attach(p);
  EXPECT_EQ(gate, p.nodes.at(p.cells.at(p.core).node).id);
  count = graph.nodes.size();
  roads = graph.links.size();
  EXPECT_THROW(graph.attach(p), std::invalid_argument);
  unchanged();
  for (auto mode : {Mode::Vehicle, Mode::Pedestrian})
    for (auto [from, to] :
         {std::pair{p.place.id, gate}, std::pair{gate, p.place.id}}) {
      auto path = graph.route(from, to, mode);
      EXPECT_DOUBLE_EQ(path.seconds, 0.);
      ASSERT_EQ(path.edges.size(), 1u);
      EXPECT_TRUE(graph.links.at(path.edges[0]).transfer);
      EXPECT_EQ(graph.nodes.at(path.nodes.front()).id, from);
      EXPECT_EQ(graph.nodes.at(path.nodes.back()).id, to);
    }
}

TEST(MetroAccess, XiangzhouCentersShareTheRegionalVehicleNetwork) {
  auto &study = m::study("xiangzhou");
  auto world = planSettlements(study.config());
  auto center = std::ranges::find(world.centers, study.region, &Center::region);
  ASSERT_NE(center, world.centers.end());
  auto p = m::plan(world, center->id, study.options);
  auto graph = buildAccess(world);
  auto oldNodes = graph.nodes.size(), oldEdges = graph.links.size();

  // Find a populated peer on the existing controlled network without relying
  // on a particular port ID, dense vertex order or hardcoded destination.
  auto from = center->id;
  Id to{};
  Route regional;
  for (auto &other : world.centers) {
    if (other.id == from)
      continue;
    auto path = graph.route(from, other.id);
    if (std::ranges::any_of(path.edges, [&](auto i) {
          return standard(graph.links.at(i).road).controlled;
        })) {
      to = other.id;
      regional = std::move(path);
      break;
    }
  }
  ASSERT_FALSE(regional.edges.empty());
  auto reversed = graph;
  auto gate = graph.attach(p);
  ASSERT_EQ(graph.nodes.size(), oldNodes + p.nodes.size());
  ASSERT_EQ(graph.links.size(), oldEdges + p.streets.size() + 1);
  EXPECT_EQ(std::ranges::count(graph.links, true, &AccessLink::transfer), 1);
  unsigned bridges = 0, ramps = 0;
  std::optional<AccessLink> expressway;
  for (size_t i = 0; i < p.streets.size(); ++i) {
    auto &s = p.streets[i];
    auto &e = graph.links[oldEdges + i];
    ASSERT_EQ(e.id, s.id);
    ASSERT_EQ(e.street, s.kind);
    ASSERT_EQ(e.road == RoadClass::Agricultural, s.farmTrack);
    ASSERT_EQ(e.crossing, s.crossing);
    ASSERT_EQ(e.ramp, s.kind == m::StreetClass::Ramp);
    ASSERT_EQ(e.a, oldNodes + s.a);
    ASSERT_EQ(e.b, oldNodes + s.b);
    auto &a = p.nodes[s.a], &b = p.nodes[s.b];
    auto run = planet::arcDistance(p.up(a.point), p.up(b.point), graph.radius);
    ASSERT_NEAR(e.meters, std::hypot(run, a.elevation - b.elevation), 1.e-7);
    ASSERT_GT(e.cost, 0.);
    if (standard(e.road).controlled)
      expressway = e;
    ramps += e.ramp;
    bridges += e.crossing == Crossing::RiverBridge;
  }
  EXPECT_GT(bridges, 0u);
  EXPECT_GT(ramps, 0u);
  ASSERT_TRUE(expressway);
  auto a = graph.nodes[expressway->a].id, b = graph.nodes[expressway->b].id;
  EXPECT_FALSE(graph.route(a, b).edges.empty());
  EXPECT_TRUE(graph.route(a, b, Mode::Pedestrian).nodes.empty());

  // Verify both modes on a real market approach, including the slower
  // agricultural road standard and the transition to the urban lattice.
  auto approach = std::ranges::find_if(p.cells, [&](const auto &c) {
    return c.pattern == m::Pattern::Farmland && !c.throughRoad;
  });
  ASSERT_NE(approach, p.cells.end());
  auto fieldGate = p.nodes.at(approach->node).id;
  auto market = p.nodes.at(p.cells.at(approach->farmService).node).id;
  for (auto mode : {Mode::Vehicle, Mode::Pedestrian}) {
    auto path = graph.route(fieldGate, market, mode);
    ASSERT_FALSE(path.edges.empty());
    double time = 0.;
    for (auto edge : path.edges) {
      auto &e = graph.links.at(edge);
      auto speed = mode == Mode::Pedestrian
                       ? 1.4
                       : (e.ramp ? 35. : standard(e.road).speedKmh) / 3.6;
      time += e.meters / speed;
    }
    EXPECT_NEAR(path.seconds, time, 1.e-6);
    EXPECT_EQ(graph.links[path.edges.front()].road, RoadClass::Agricultural);
  }

  unsigned checked = 0;
  for (auto &c : p.centers) {
    if (!c.secondary && c.cell != p.core)
      continue;
    auto junction = p.nodes.at(p.cells.at(c.cell).node).id;
    auto walk = graph.route(junction, gate, Mode::Pedestrian);
    ASSERT_FALSE(walk.nodes.empty());
    for (auto i : walk.edges) {
      auto &e = graph.links.at(i);
      ASSERT_TRUE(e.street);
      ASSERT_FALSE(e.ramp || standard(e.road).controlled);
    }
    auto route = graph.route(junction, to);
    ASSERT_FALSE(route.nodes.empty());
    auto transfer = std::ranges::find_if(
        route.edges, [&](auto i) { return graph.links.at(i).transfer; });
    ASSERT_NE(transfer, route.edges.end());
    EXPECT_TRUE(std::equal(std::next(transfer), route.edges.end(),
                           regional.edges.begin(), regional.edges.end()));
    EXPECT_EQ(graph.nodes[route.nodes.front()].id, junction);
    EXPECT_EQ(graph.nodes[route.nodes.back()].id, to);
    EXPECT_GE(route.seconds, regional.seconds);
    ++checked;
  }
  EXPECT_GT(checked, 2u);

  // Changing dense import order may not change the sequence of stable links.
  std::ranges::reverse(p.streets);
  EXPECT_EQ(reversed.attach(p), gate);
  auto start = p.nodes[p.cells[p.centers.back().cell].node].id;
  auto forward = graph.route(start, to), backward = reversed.route(start, to);
  ASSERT_FALSE(forward.edges.empty());
  EXPECT_DOUBLE_EQ(forward.seconds, backward.seconds);
  EXPECT_TRUE(std::ranges::equal(
      forward.edges, backward.edges, {},
      [&](auto i) { return graph.links.at(i).id; },
      [&](auto i) { return reversed.links.at(i).id; }));
}
} // namespace
} // namespace omg::city
