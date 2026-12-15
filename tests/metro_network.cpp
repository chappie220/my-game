#include "engine/settlement/metro/stages.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <map>
#include <queue>
#include <set>

namespace omg::city::metro {
namespace {
// Two river banks on a skewed, sloping site. The last two rows connect a
// farm by road through fields, with no urban subdivisions on that approach.
Plan site(unsigned apron = 0) {
  Plan p;
  p.id = 774;
  p.scale = Scale::Metropolis;
  p.pitch = 480.;
  p.frame = planet::Tangent::at({p.world.radius, 0., 0.});
  p.side = 17 + 2 * apron;
  p.cells.resize(p.side * p.side);
  auto at = [&](unsigned x, unsigned y) {
    return (y + apron) * p.side + x + apron;
  };
  auto point = [&](double x, double y) {
    return p.pitch * Point(x - 8. + .05 * (y - 8.), y - 8. + .012 * (x - 8.));
  };
  auto height = [](Point v) { return 40. + v.x * .002 - v.y * .003; };
  for (unsigned y = 0; y < 17; ++y) {
    for (unsigned x = 0; x < 17; ++x) {
      unsigned i = at(x, y);
      auto &c = p.cells[i];
      c.id = derive(p.id, 98, y * 17 + x);
      c.corners = {point(x - .5, y - .5), point(x + .5, y - .5),
                   point(x + .5, y + .5), point(x - .5, y + .5)};
      std::ranges::transform(c.corners, c.heights.begin(), height);
      c.center = point(x, y);
      c.elevation = height(c.center);
      c.area = p.area(c.corners);
      c.terrain = x == 4 ? GroundType::River : GroundType::Land;
      c.pattern = x == 4               ? Pattern::Natural
                  : y < 15             ? Pattern::Urban
                  : y == 16 && x == 16 ? Pattern::Farm
                                       : Pattern::Farmland;
      if (c.built()) {
        c.district = c.pattern == Pattern::Farm ? 3
                     : x < 4                    ? 1
                     : x >= 14                  ? 2
                     : y < 4                    ? 4
                                                : 0;
        c.density = x < 4 ? .88 : x >= 14 ? .18 : .68;
      }
      if (x && y < 15 && x != 4 && x != 5)
        p.links.push_back({i - 1, i});
      if (y && x != 4 && (y < 15 || x == 16))
        p.links.push_back({i - p.side, i});
      if (x == 5 && (y == 4 || y == 11)) {
        auto start = point(3.5, y), end = point(4.5, y);
        p.links.push_back({i - 2,
                           i,
                           Crossing::RiverBridge,
                           {{start, height(start)},
                            {point(4., y), height(point(4., y)) + 6.},
                            {end, height(end)}}});
      }
    }
  }
  p.core = at(8, 8);
  p.centers = {{1, Function::Core, p.core, 0, 1200., false},
               {2, Function::Commercial, at(2, 3), 1, 1000., true},
               {3, Function::Industry, at(14, 12), 2, 950., true},
               {4, Function::Agriculture, at(16, 16), 3, 420., false},
               {5, Function::MediumDensity, at(7, 2), 4, 950., true}};
  for (auto &center : p.centers) {
    auto &d = p.districts.emplace_back();
    d.role = center.role;
    d.center = unsigned(p.districts.size() - 1);
  }
  return p;
}

TEST(MetroNetwork, SharedPortsBridgeDeckAndControlledAccess) {
  auto p = site();
  connect(p);
  std::vector<std::vector<unsigned>> adj(p.nodes.size());
  std::set<Id> ids;
  std::set<std::pair<unsigned, unsigned>> edges;
  std::set<std::tuple<double, double, double>> points;
  std::set<StreetClass> classes;
  unsigned bridges = 0, exits = 0, freight = 0, rail = 0;
  for (auto &n : p.nodes) {
    EXPECT_TRUE(ids.insert(n.id).second);
    EXPECT_TRUE(points.emplace(n.point.x, n.point.y, n.elevation).second);
    EXPECT_NE(p.cells.at(n.cell).terrain, GroundType::River);
  }
  for (auto &r : p.streets) {
    EXPECT_TRUE(ids.insert(r.id).second);
    classes.insert(r.kind);
    EXPECT_TRUE(edges.insert(std::minmax(r.a, r.b)).second);
    auto &a = p.nodes.at(r.a), &b = p.nodes.at(r.b);
    EXPECT_GT(glm::distance(a.point, b.point), 1.);
    EXPECT_LT(std::abs(a.elevation - b.elevation) /
                  glm::distance(a.point, b.point),
              .10);
    if (r.kind <= StreetClass::UrbanExpressway) {
      EXPECT_TRUE(a.elevated && b.elevated);
    }
    if (r.crossing == Crossing::RiverBridge)
      ++bridges;
    else if (a.elevated != b.elevated) {
      EXPECT_EQ(r.kind, StreetClass::Ramp);
      ++exits;
    }
    freight += r.freight;
    rail += r.railReserve;
    adj[r.a].push_back(r.b);
    adj[r.b].push_back(r.a);
  }
  EXPECT_EQ(classes.size(), 8u);
  EXPECT_EQ(bridges, 4u);
  EXPECT_GE(exits, 4u);
  EXPECT_GT(freight, 0u);
  EXPECT_GT(rail, 0u);
  std::vector<bool> seen(p.nodes.size());
  auto start = p.cells.at(p.core).node;
  seen.at(start) = true;
  std::queue<unsigned> pending;
  pending.push(start);
  while (!pending.empty()) {
    auto q = pending.front();
    pending.pop();
    for (unsigned v : adj[q])
      if (!seen[v]) {
        seen[v] = true;
        pending.push(v);
      }
  }
  EXPECT_EQ(std::ranges::count(seen, false), 0);
  std::set<unsigned> counts;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (!c.built()) {
      EXPECT_EQ(c.blockCount, 0u);
      continue;
    }
    ASSERT_TRUE(seen.at(c.node));
    EXPECT_LT(glm::distance(c.center, p.nodes.at(c.node).point), 1.e-6);
    EXPECT_GE(c.access, 0.);
    EXPECT_LE(c.access, 1.);
    counts.insert(c.blockCount);
    double area = 0;
    for (auto &b : p.blocksOf(i)) {
      EXPECT_TRUE(ids.insert(b.id).second);
      EXPECT_EQ(b.cell, i);
      auto shape = p.outline(b);
      for (unsigned j = 0; j < 4; ++j) {
        auto &s = p.streets.at(b.frontage[j]);
        EXPECT_GE(b.halfWidth[j], s.width * .5);
        EXPECT_EQ(s.crossing, Crossing::Surface);
        auto axis = glm::normalize(shape[(j + 1) % 4] - shape[j]);
        for (unsigned v : {s.a, s.b})
          EXPECT_NEAR(
              glm::dot(Point(-axis.y, axis.x), p.nodes[v].point - shape[j]), 0.,
              1.e-6);
      }
      EXPECT_GT(b.area, 0.);
      area += b.area;
    }
    EXPECT_NEAR(area, c.area, .001);
  }
  EXPECT_GE(counts.size(), 2u);
}

TEST(MetroNetwork, ExpresswaysHaveGroundExitsAndBridgeClearance) {
  auto p = site();
  connect(p);
  std::map<std::pair<double, double>, std::vector<double>> levels;
  std::vector<std::vector<unsigned>> controlled(p.nodes.size());
  std::vector<unsigned> exits(p.nodes.size());
  std::set<unsigned> landings;
  unsigned shoulders = 0;
  for (auto &s : p.streets) {
    auto &a = p.nodes[s.a], &b = p.nodes[s.b];
    if (s.kind == StreetClass::Ramp) {
      ASSERT_TRUE(a.elevated);
      EXPECT_GT(glm::distance(a.point, b.point), 90.);
      if (!b.elevated) {
        EXPECT_TRUE(landings.insert(s.b).second);
        ++exits[s.a];
      }
    }
    if (s.crossing == Crossing::Surface && s.width >= 32.)
      ++shoulders;
    if (a.elevated && b.elevated) {
      controlled[s.a].push_back(s.b);
      controlled[s.b].push_back(s.a);
    }
  }
  EXPECT_GE(shoulders, 3 * landings.size());
  std::vector<bool> visited(p.nodes.size());
  unsigned corridors = 0;
  for (unsigned i = 0; i < p.nodes.size(); ++i) {
    auto &n = p.nodes[i];
    auto ground = 40. + n.point.x * .002 - n.point.y * .003;
    if (!n.elevated)
      continue;
    EXPECT_GE(n.elevation - ground, 4.9);
    auto &heights = levels[{n.point.x, n.point.y}];
    for (auto z : heights)
      EXPECT_GE(std::abs(n.elevation - z), 7.);
    heights.push_back(n.elevation);
    if (visited[i])
      continue;
    ++corridors;
    unsigned count = 0;
    std::queue<unsigned> pending;
    pending.push(i);
    visited[i] = true;
    while (!pending.empty()) {
      auto x = pending.front();
      pending.pop();
      count += exits[x];
      EXPECT_GE(controlled[x].size() + exits[x], 2u);
      for (auto y : controlled[x])
        if (!visited[y]) {
          visited[y] = true;
          pending.push(y);
        }
    }
    EXPECT_GE(count, 2u);
  }
  EXPECT_EQ(corridors, 2u);
}

TEST(MetroNetwork, LogicalIdentitiesSurviveExpansionAndReversedLinks) {
  auto a = site(), b = site(4);
  std::ranges::reverse(b.links);
  for (auto &link : b.links) {
    std::swap(link.a, link.b);
    std::ranges::reverse(link.deck);
  }
  connect(a);
  connect(b);
  auto collect = [](const Plan &p) {
    std::map<Id, std::tuple<Id, Id, unsigned>> result;
    for (auto &r : p.streets)
      result[r.id] = {p.nodes[r.a].id, p.nodes[r.b].id, unsigned(r.kind)};
    for (auto &block : p.blocks)
      result[block.id] = {p.cells[block.cell].id, p.nodes[block.nodes[0]].id,
                          0};
    return result;
  };
  EXPECT_EQ(collect(a), collect(b));
}

TEST(MetroNetwork, RejectsMissingCrossingsAndMisalignedDecks) {
  auto p = site();
  auto isBridge = [](auto &l) { return l.crossing == Crossing::RiverBridge; };
  auto missing = p, shifted = p, closed = p, steep = p;
  closed.cells.at(p.core).terrain = GroundType::Preserve;
  EXPECT_ANY_THROW(connect(closed));
  std::ranges::find_if(steep.links, isBridge)->deck[1].z += 100.;
  EXPECT_ANY_THROW(connect(steep));
  std::erase_if(missing.links, isBridge);
  EXPECT_ANY_THROW(connect(missing));
  std::ranges::find_if(shifted.links, isBridge)->deck.front().x += 2.;
  EXPECT_ANY_THROW(connect(shifted));
  p.links.push_back(p.links.front());
  EXPECT_ANY_THROW(connect(p));
}
} // namespace
} // namespace omg::city::metro
