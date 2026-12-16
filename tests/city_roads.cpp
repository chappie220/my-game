#include "engine/settlement/roads.hpp"
#include "engine/settlement/paving_surface.hpp"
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
  EXPECT_EQ(g.expanded, 0u); // All reservations fit directly on this plane.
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
TEST(CityRoads, RoadMaterialsAndChamfers) {
  Graph g;
  g.nodes = {{1, {}}, {2, {35, 0}}};
  g.edges = {{3, 0, 1, Road::Local, 8, .09, {{}, {35, 0}}}};
  const auto m = pave(g, plane);
  std::set<float> finishes, rises;
  for (auto mesh : {&m.streets, &m.sidewalks}) {
    for (auto &v : mesh->vertices) {
      EXPECT_NEAR(v.uv.x, v.position.x, .0001);
      EXPECT_NEAR(v.uv.y, v.position.y, .0001);
      EXPECT_NEAR(glm::length(glm::vec3(v.tangent)), 1., .0001);
      finishes.insert(v.metalRough.y);
      if (v.metalRough.y == float(Paving::kerb))
        rises.insert(v.metalRough.x);
    }
  }
  for (const auto &v : m.streets.vertices)
    if (v.metalRough.y == float(Paving::stripe)) { EXPECT_EQ(v.albedo, yellowPaint); }
  for (auto surface : {Paving::asphalt, Paving::stripe, Paving::slab, Paving::kerb})
    EXPECT_TRUE(finishes.contains(float(surface)));
  for (auto station : kerbProfile)
    EXPECT_TRUE(rises.contains(station.rise));
}
TEST(CityRoads, CrossingSetbacksFitOnShortEdges) {
  EXPECT_FALSE(Crossings(Road::Local, 14.69, 5., 5.).marked);
  EXPECT_TRUE(Crossings(Road::Local, 14.71, 5., 5.).marked);
  EXPECT_FALSE(Crossings(Road::Local, 7.34, 0., 5.).marked);
  EXPECT_TRUE(Crossings(Road::Local, 7.36, 0., 5.).marked);
}
TEST(CityRoads, RoundedCornersAndBothApproachMarkings) {
  // The length deliberately isn't a multiple of the dash pitch.
  constexpr double span = 58.73;
  Graph g;
  g.nodes = {{1, {}}, {2, {span, 0}}};
  g.edges = {{3, 0, 1, Road::Local, 8, .09, {{}, {span, 0}}}};
  for (unsigned i = 0; i < 2; ++i) {
    for (Point d : {Point{i ? 40. : -40., 0}, Point{0, 40}, Point{0, -40}}) {
      auto p = g.nodes[i].p;
      unsigned n = g.nodes.size();
      g.nodes.push_back({2 * n, p + d});
      g.edges.push_back({2 * n + 1, i, n, Road::Local, 8, .09, {p, p + d}});
    }
  }
  auto m = pave(g, plane);
  ASSERT_EQ(g.intersections.size(), 2u);
  auto &hub = g.intersections.front();
  double cut = std::sqrt(hub.radius * hub.radius - 16.);
  unsigned arc = 0;
  for (auto p : hub.boundary)
    if (p.x > 4 && p.y > 4) {
      EXPECT_NEAR(glm::distance(p, Point(cut)), cut - 4., .001);
      ++arc;
    }
  EXPECT_GE(arc, 12u);

  const auto profile = RoadSection::surveyed(4.);
  for (double sign : {1., -1.}) {
    SCOPED_TRACE(sign);
    std::map<std::pair<float, float>, double> bars;
    double stopArea = 0., stopStart = span, lastWhite = 0.;
    std::set<std::pair<bool,int>> lowered;
    auto distance = [&](glm::vec3 p) {
      return (sign > 0 ? p.x : span - p.x) - cut;
    };
    // Integrate actual painted triangles by transverse interval. A missing
    // slice, a transverse rumble strip or a dash in the gap changes the area.
    const auto &street = m.streets;
    double solidArea = 0.;
    std::set<bool> edges;
    for (size_t i = 0; i < street.indices.size(); i += 3) {
      const auto &v = street.vertices[street.indices[i]];
      const auto a = v.position, b = street.vertices[street.indices[i+1]].position,
                 c = street.vertices[street.indices[i+2]].position;
      const auto [lo, hi] = std::minmax({distance(a), distance(b), distance(c)});
      if (hi < 0 || lo >= 18.15 - .0001) continue;
      const auto area = .5 * glm::cross(b-a, c-a).z;
      if (v.metalRough.y == float(Paving::asphalt)) {
        const bool marked = lo >= 6.1499;
        for (size_t j = i; j < i+3; ++j) {
          const auto &u = street.vertices[street.indices[j]];
          EXPECT_EQ(u.albedo.g > .09f, marked);
          if (marked && std::abs(distance(u.position)-6.15) < .0001 &&
              std::abs(std::abs(u.metalRough.x)-.927) < .0001)
            edges.insert(u.position.y > 0);
        }
        continue;
      }
      ASSERT_EQ(v.metalRough.y, float(Paving::stripe));
      if (v.albedo == yellowPaint) {
        EXPECT_GE(lo, 6.1499);
        EXPECT_LE(hi, 18.1501);
        for (auto p : {a,b,c}) EXPECT_LE(std::abs(p.y), .0751);
        solidArea += area;
        continue;
      }
      EXPECT_EQ(v.albedo, whitePaint);
      EXPECT_GT(area, 0.);
      for (auto p : {a,b,c}) {
        EXPECT_NEAR(p.z - plane(Point(p)).height, profile.roadHeight(std::abs(p.y)), .0001);
        EXPECT_LE(std::abs(p.y), profile.lane * .927 + .0001);
      }
      if (lo >= 5.7999 && hi <= 6.1501) {
        for (auto p : {a,b,c}) EXPECT_GE(sign * p.y, -.0751);
        stopStart = std::min(stopStart, lo);
        stopArea += area;
      } else {
        EXPECT_GE(lo, .5999);
        EXPECT_LE(hi, 4.2001);
        lastWhite = std::max(lastWhite, hi);
        auto interval = std::minmax({a.y,b.y,c.y});
        // The crown splits the central bar into two equal sloping halves.
        if (interval.first == 0 || interval.second == 0) {
          const float half = interval.second - interval.first;
          interval = {-half,half};
        }
        bars[interval] += area;
      }
    }
    ASSERT_EQ(bars.size(), 6u);
    EXPECT_EQ(edges.size(), 2u);
    EXPECT_NEAR(solidArea, .15 * 12., .0001);
    EXPECT_NEAR(stopStart - lastWhite, 1.6, .0001);
    const double end = bars.rbegin()->first.second;
    EXPECT_NEAR(bars.begin()->first.first, -end, .0001);
    EXPECT_NEAR(profile.lane - end, .4, .05);
    EXPECT_NEAR(stopArea, .35 * (profile.lane * .927 + .075), .0001);
    double previous = -end;
    for (const auto &[interval, area] : bars) {
      const auto [left, right] = interval;
      if (left > -end) {
        EXPECT_NEAR(left - previous, .50, .05);
      }
      EXPECT_NEAR(right - left, .40, .03);
      EXPECT_NEAR(area, 3.6 * (right - left), .0001);
      previous = right;
    }
    std::set<bool> warnings;
    for (auto &v : m.sidewalks.vertices) {
      auto d = distance(v.position);
      if (d < .59 || d > 4.21)
        continue;
      EXPECT_NEAR(v.position.z - plane(Point(v.position)).height, .09, .0001);
      if (v.metalRough.y == float(Paving::slab) && v.metalRough.x == 1.f)
        warnings.insert(v.position.y > 0);
      lowered.emplace(v.position.y > 0, int(std::round(d * 100)));
    }
    EXPECT_EQ(warnings.size(), 2u);
    for (bool side : {false,true}) {
      EXPECT_TRUE(lowered.contains({side,60}));
      EXPECT_TRUE(lowered.contains({side,420}));
    }
  }
}
TEST(CityRoads, ThroughKerbAndSlabStayStraightAcrossTee) {
  Graph g;
  g.nodes = {{1,{}}, {2,{-50,0}}, {3,{50,0}}, {4,{0,50}}};
  for (unsigned i=1; i<=3; ++i)
    g.edges.push_back({10+i,0,i,Road::Local,i==3 ? 8. : frontageWidth,.12,{{},g.nodes[i].p}});
  const auto m=pave(g,plane);
  const double cut=approachCut(g,0,frontageWidth*.5);
  unsigned points=0;
  for (const auto &v : m.sidewalks.vertices) {
    if (std::abs(v.position.x)>cut+1.e-4 || v.position.y>=0.) continue;
    const double y=-v.position.y;
    if (v.metalRough.y==float(Paving::slab))
      EXPECT_NEAR(std::min(std::abs(y-4.48),std::abs(y-6.95)),0.,.0001);
    else if (v.metalRough.x==0.f) {
      EXPECT_NEAR(y,4.3,.0001);
      ++points;
    }
  }
  EXPECT_GT(points,8u);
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
    std::set<Key> approachInterior;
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
        if (mesh == &m.streets && v.uv.x > 0 && v.uv.x <= 7.35f &&
            std::abs(v.metalRough.x) < .999f)
          approachInterior.insert(a);
        if (b < a)
          std::swap(a, b);
        ++incidence[{a, b}];
      }
    }
    // Check the entire hub against its actual outer edge. At a tee the
    // sidewalk opposite the branch can continue straight through the disc.
    std::set<std::pair<Key, Key>> perimeter;
    for (size_t i = 0; i < hub.boundary.size(); ++i) {
      auto endpoint = [&](size_t j) {
        auto p = hub.boundary[j % hub.boundary.size()];
        return key(glm::vec3(p, plane(p).height + .18));
      };
      auto a = endpoint(i), b = endpoint(i + 1);
      perimeter.insert(std::minmax(a, b));
    }
    for (auto &[pair, n] : incidence) {
      EXPECT_LE(n, 2u);
      auto inside = [&](Key p) {
        return std::hypot(p[0], p[1]) < hub.radius * 1000. - 1.;
      };
      if (inside(pair.first) || inside(pair.second) ||
          approachInterior.contains(pair.first) || approachInterior.contains(pair.second)) {
        EXPECT_EQ(n, perimeter.contains(pair) ? 1u : 2u);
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
    EXPECT_EQ(e.line.size(),2u);
    if (e.road==Road::Arterial) {
      for (auto point:e.line) EXPECT_NEAR(point.y,0.,1.e-8);
    }
    if (e.road!=Road::Path) for (const auto &other:g.edges) {
      if (other.road==Road::Path || e.b!=other.a) continue;
      const auto u=glm::normalize(e.line.back()-e.line.front());
      const auto v=glm::normalize(other.line.back()-other.line.front());
      if (glm::dot(u,v)>.999999) { EXPECT_EQ(e.width,other.width); }
    }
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
