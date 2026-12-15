#include "engine/settlement/roads.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <map>
#include <numbers>
#include <set>
namespace omg::city {
namespace {
Ground plane(Point p) { return {.017 * p.x - .009 * p.y, .02}; }
TEST(CityRoads, HierarchyAndReplay) {
  Layout layout{};
  layout.kind = Kind::Urban;
  auto g = roads(layout, plane);
  auto again = roads(layout, plane);
  std::set<Id> ids;
  std::set<Road> types;
  ASSERT_EQ(g.edges.size(), again.edges.size());
  ASSERT_EQ(g.nodes.size(), 9u);
  EXPECT_GT(g.expanded, 0u);
  for (unsigned i = 0; i < g.nodes.size(); ++i) {
    EXPECT_TRUE(ids.insert(g.nodes[i].id).second);
    EXPECT_TRUE(std::isfinite(navigate(g, 0, i, Mode::Pedestrian).seconds));
    EXPECT_TRUE(std::isfinite(navigate(g, i, 0, Mode::Vehicle).seconds));
  }
  for (unsigned i = 0; i < g.edges.size(); ++i) {
    auto &e = g.edges[i];
    types.insert(e.road);
    EXPECT_TRUE(ids.insert(e.id).second);
    EXPECT_EQ(e.id, again.edges[i].id);
    EXPECT_EQ(e.line, again.edges[i].line);
    for (size_t j = 1; j < e.line.size(); ++j) {
      auto a = e.line[j - 1], b = e.line[j];
      EXPECT_LE(std::abs(plane(a).height - plane(b).height),
                glm::distance(a, b) * e.gradeLimit);
    }
  }
  EXPECT_EQ(types.size(), 6u);
}
TEST(CityRoads, ChannelAtSurveyOriginUsesOneAccessibleNeighbourhood) {
  Layout layout{};
  layout.rings = 4;
  layout.kind = Kind::Urban;
  auto sample = [](Point p) {
    Ground g;
    g.river = std::abs(p.x) < 12.;
    return g;
  };
  auto g = roads(layout, sample);
  ASSERT_FALSE(polygonize(layout, g).blocks.empty());
  for (unsigned i = 0; i < g.nodes.size(); ++i) {
    EXPECT_GT(g.nodes[i].p.x * g.nodes.front().p.x, 0.);
    EXPECT_TRUE(std::isfinite(navigate(g, 0, i, Mode::Vehicle).seconds));
  }
}
TEST(CityRoads, DeniedGroundAndMode) {
  Layout l{};
  for (auto g : {Ground{0, .3}, Ground{0, 0, 0, .9}, Ground{0, 0, 0, 0, .6}}) {
    auto empty = roads(l, [g](Point) { return g; });
    EXPECT_TRUE(empty.nodes.empty());
    EXPECT_TRUE(empty.edges.empty());
  }
  auto cut = roads(l, [](Point p) {
    return Ground{0, 0, 0, 0, p.x > 23 && p.x < 45 ? 1. : 0.};
  });
  for (auto &n : cut.nodes)
    EXPECT_LT(n.p.x, 23.);
  Graph isolated;
  isolated.nodes = {{1, {}}, {2, {10, 0}}};
  isolated.edges = {{3, 0, 1, Road::Path, 3, .09, {{}, {10, 0}}}};
  EXPECT_TRUE(std::isinf(navigate(isolated, 0, 1, Mode::Vehicle).seconds));
  EXPECT_NEAR(navigate(isolated, 0, 1, Mode::Pedestrian).seconds, 10. / 1.4,
              1e-8);
  isolated.edges.front().road = Road::Highway;
  EXPECT_TRUE(std::isinf(navigate(isolated, 0, 1, Mode::Pedestrian).seconds));
}
TEST(CityRoads, ManifoldClippedJunctions) {
  for (auto kind :
       {Junction::Cross, Junction::Tee, Junction::Multi, Junction::Roundabout,
        Junction::Merge, Junction::Crossing}) {
    Graph g;
    unsigned count = kind == Junction::Tee     ? 3
                     : kind == Junction::Multi ? 5
                     : kind == Junction::Merge ? 2
                                               : 4;
    g.nodes.push_back({1, {}});
    for (unsigned i = 0; i < count; ++i) {
      double angle = i * 2 * std::numbers::pi / count;
      Point p = 40. * Point(std::cos(angle), std::sin(angle));
      g.nodes.push_back({i + 2, p});
      Road r = kind == Junction::Crossing && !i ? Road::Path
               : kind == Junction::Roundabout
                   ? (i % 2 ? Road::Collector : Road::Arterial)
                   : Road::Local;
      g.edges.push_back({i + 10, 0, i + 1, r, 8, .12, {{}, p}});
    }
    auto m = pave(g, plane);
    ASSERT_EQ(g.intersections.size(), 1u);
    EXPECT_EQ(g.intersections[0].kind, kind);
    auto &hub = g.intersections.front();
    for (auto &e : g.edges) {
      auto u = glm::normalize(e.line.back());
      auto side = Point(-u.y, u.x);
      double cut = std::sqrt(hub.radius * hub.radius - 16);
      // Both sides of the crossing and at least two metres of sight leg.
      for (double width : {-4., 4.}) {
        auto end = (cut + 6.) * u + width * side;
        for (size_t k = 0; k < hub.exclusion.size(); ++k) {
          auto start = hub.exclusion[k];
          auto d = hub.exclusion[(k + 1) % hub.exclusion.size()] - start;
          EXPECT_GE(glm::dot(Point(-d.y, d.x), end - start), -1e-8);
        }
      }
    }
    using Key = std::array<int, 3>;
    std::map<std::pair<Key, Key>, unsigned> incidence;
    auto key = [](glm::vec3 v) {
      return Key{int(std::round(v.x * 1000)), int(std::round(v.y * 1000)),
                 int(std::round(v.z * 1000))};
    };
    for (auto *mesh : {&m.streets, &m.junctions, &m.sidewalks}) {
      ASSERT_FALSE(mesh->indices.empty());
      for (size_t k = 0; k < mesh->indices.size(); ++k) {
        auto &v = mesh->vertices[mesh->indices[k]];
        EXPECT_GT(v.normal.z, 0);
        EXPECT_GE(v.position.z - plane(Point(v.position)).height, .089);
        auto a = key(v.position),
             b = key(mesh->vertices[mesh->indices[k - k % 3 + (k + 1) % 3]]
                         .position);
        if (b < a)
          std::swap(a, b);
        ++incidence[{a, b}];
      }
    }
    // Every internal edge of the common hub is shared by exactly two triangles.
    for (auto &[pair, n] : incidence) {
      EXPECT_LE(n, 2u);
      auto a = pair.first;
      if (std::hypot(a[0], a[1]) < 5000) {
        EXPECT_EQ(n, 2u);
      }
    }
    auto id = g.intersections[0].id;
    pave(g, plane);
    EXPECT_EQ(g.intersections.size(), 1u);
    EXPECT_EQ(g.intersections[0].id, id);
  }
}
TEST(CityRoads, UrbanHierarchyAndInfill) {
  Layout l{};
  l.id = 358;
  l.kind = Kind::Urban;
  l.rings = 4;
  l.spacing = 61;
  l.aspect = 1.15;
  l.districts = {{1, Zone::Residential, {-132, -115}, 130},
                 {2, Zone::Mixed, {130, -114}, 120},
                 {3, Zone::Commercial, {120, 130}, 120},
                 {4, Zone::Public, {-120, 130}, 120}};
  auto g = roads(l, plane);
  auto copy = roads(l, plane);
  ASSERT_EQ(g.edges.size(), copy.edges.size());
  std::set<Id> ids;
  std::set<Road> types;
  for (size_t i = 0; i < g.edges.size(); ++i) {
    auto &e = g.edges[i];
    types.insert(e.road);
    EXPECT_TRUE(ids.insert(e.id).second);
    EXPECT_EQ(e.line, copy.edges[i].line);
    EXPECT_EQ(e.id, copy.edges[i].id);
  }
  for (auto kind :
       {Road::Arterial, Road::Collector, Road::Local, Road::Service})
    EXPECT_TRUE(types.contains(kind));
  for (unsigned i = 0; i < g.nodes.size(); ++i)
    for (auto mode : {Mode::Pedestrian, Mode::Vehicle})
      EXPECT_TRUE(std::isfinite(navigate(g, 0, i, mode).seconds));
  pave(g, plane, [](Point) { return false; });
  EXPECT_GT(
      std::ranges::count(g.intersections, Junction::Tee, &Intersection::kind),
      12);
  auto blocks = polygonize(l, g).blocks;
  ASSERT_GT(blocks.size(), 20u);
  std::ranges::sort(blocks, {}, &Block::area);
  EXPECT_GT(blocks[blocks.size() * 9 / 10].area,
            blocks[blocks.size() / 10].area * 2.);
  EXPECT_EQ(blocks.size(), g.edges.size() + 1 - g.nodes.size());
  for (auto &j : g.intersections) {
    EXPECT_EQ(j.exclusion, exclusionZone(g, j));
    ASSERT_GE(j.exclusion.size(), 3u);
    for (size_t i = 0; i < j.exclusion.size(); ++i) {
      auto a = j.exclusion[i], b = j.exclusion[(i + 1) % j.exclusion.size()];
      auto v = glm::normalize(b - a);
      EXPECT_GE(glm::dot(Point{-v.y, v.x}, g.nodes[j.node].p - a),
                j.radius - 1e-8);
    }
  }
}
TEST(CityRoads, RiverCutsCenterAndShoulder) {
  Layout l{};
  l.kind = Kind::Town;
  l.rings = 3;
  auto river = [](Point p) {
    Ground g = plane(p);
    if (p.x > 62 && p.x < 95)
      g.river = .5;
    return g;
  };
  auto g = roads(l, river);
  ASSERT_FALSE(g.edges.empty());
  for (auto &e : g.edges)
    for (size_t k = 1; k < e.line.size(); ++k) {
      Point a = e.line[k - 1], b = e.line[k];
      auto d = glm::normalize(b - a);
      EXPECT_LE(std::max(a.x, b.x) + .5 * std::abs(d.y) * e.width, 62.);
    }
}
TEST(CityRoads, ShortApproachesReserveMiter) {
  for (unsigned id : {45u, 57u, 101u, 105u}) {
    Layout l{};
    l.id = id;
    l.rings = 1 + id % 3;
    l.kind = Kind(id % 8);
    l.aspect = 1.5;
    Survey s = [id](Point p) {
      return Ground{.03 * p.x + .27 * std::sin(p.y * .2) * std::cos(p.x * .3),
                    .02, .035 * std::cos(.05 * p.y),
                    std::sin(p.x * .1 + id) * std::cos(.08 * p.y) * .94};
    };
    auto g = roads(l, s);
    ASSERT_FALSE(g.edges.empty());
    EXPECT_NO_THROW(pave(g, s));
  }
}
} // namespace
} // namespace omg::city
