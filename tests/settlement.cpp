#include "engine/planet/coordinates.hpp"
#include "engine/settlement/contact.hpp"
#include "engine/settlement/roads.hpp"
#include <algorithm>
#include <fstream>
#include <gtest/gtest.h>
#include <numeric>
#include <unistd.h>

namespace omg::city {
namespace {
using D = glm::dvec3;
double distanceSeg(D a, D b, D c, D d) {
  auto u = b - a, v = d - c, w = a - c;
  auto unit = [](double x) { return std::clamp(x, 0., 1.); };
  auto aa = dot(u, u), bb = dot(u, v), cc = dot(v, v), dd = dot(u, w),
       ee = dot(v, w), det = aa * cc - bb * bb;
  double s = det > 1e-10 ? unit((bb * ee - cc * dd) / det) : 0.;
  double t = unit((bb * s + ee) / cc);
  s = unit((bb * t - dd) / aa);
  return length(w + s * u - t * v);
}
bool separated(const Polygon &a, const Polygon &b) {
  for (size_t i = 0; i < a.size(); ++i) {
    auto p = a[i], d = a[(i + 1) % a.size()] - p;
    if (std::ranges::all_of(b, [&](auto q) {
          return glm::dot(q - p, Point{-d.y, d.x}) < 1e-6;
        }))
      return true;
  }
  return false;
}
class SettlementTerrain : public testing::TestWithParam<const char *> {};
TEST_P(SettlementTerrain, ConnectedFromSurveyToConsumers) {
  Request r{};
  r.config = scenario(GetParam());
  auto s = generate(r);
  ASSERT_TRUE(s.site.chosen);
  auto &best = s.site.candidates.at(*s.site.chosen);
  EXPECT_NEAR(best.score,
              std::accumulate(best.terms.begin(), best.terms.end(), 0.),
              1.e-12);
  for (auto &a : s.site.candidates)
    if (a.rejected.empty()) {
      EXPECT_GE(best.score, a.score);
    }
  auto &grid = *s.grid;
  EXPECT_NEAR(grid(Point{}).height, best.ground.height, 1e-6);
  EXPECT_THROW(grid(Point(grid.extent() + 1, 0)), std::out_of_range);
  auto &g = s.graph;
  ASSERT_FALSE(g.edges.empty());
  EXPECT_FALSE(g.intersections.empty());
  for (auto &j : g.intersections) {
    EXPECT_GE(j.boundary.size(), 3u);
    EXPECT_LT(j.node, g.nodes.size());
  }
  EXPECT_FALSE(s.pavement.streets.indices.empty());
  EXPECT_FALSE(s.pavement.junctions.indices.empty());
  EXPECT_FALSE(s.pavement.sidewalks.indices.empty());
  for (auto &e : g.edges) {
    EXPECT_TRUE(std::isfinite(navigate(g, 0, e.a, Mode::Pedestrian).seconds));
    EXPECT_EQ(g.nodes.at(e.a).p, e.line.front());
    EXPECT_EQ(g.nodes.at(e.b).p, e.line.back());
    for (unsigned i = 1; i < e.line.size(); ++i) {
      auto a = e.line[i - 1], b = e.line[i];
      double length = glm::distance(a, b);
      auto n = unsigned(std::ceil(length / 1.5));
      double prev = grid(a).height;
      for (unsigned k = 1; k <= n; ++k) {
        auto p = glm::mix(a, b, double(k) / n);
        auto t = grid(p);
        EXPECT_LT(t.water, .5);
        EXPECT_LT(t.flood, .8);
        EXPECT_LE(std::abs(t.height - prev) * n / length, e.gradeLimit + 1e-8);
        prev = t.height;
      }
    }
  }
  ASSERT_FALSE(s.blocks.blocks.empty());
  for (auto &b : s.blocks.blocks) {
    EXPECT_GT(b.area, 0);
    unsigned corners = 0;
    for (auto i : b.edges)
      corners += g.edges.at(i).line.size() - 1;
    if (b.openFrontage) {
      ASSERT_EQ(b.edges.size(), 1u);
      EXPECT_EQ(corners, 1u);
      ASSERT_EQ(b.boundary.size(), 4u);
      auto &line = g.edges.at(b.edges.front()).line;
      EXPECT_TRUE((line[0] == b.boundary[0] && line[1] == b.boundary[1]) ||
                  (line[1] == b.boundary[0] && line[0] == b.boundary[1]));
    } else
      EXPECT_EQ(corners, b.boundary.size());
  }
  ASSERT_FALSE(s.parcels.empty());
  for (auto &p : s.parcels) {
    auto &e = g.edges.at(p.edge);
    EXPECT_NE(e.road, Road::Highway);
    EXPECT_TRUE(std::isfinite(navigate(g, 0, e.a, Mode::Pedestrian).seconds));
    EXPECT_GT(p.frontage, 0);
    for (auto &j : g.intersections)
      for (auto q : p.boundary)
        EXPECT_GE(glm::distance(q, g.nodes.at(j.node).p), j.radius + .2999);
    EXPECT_GT(p.area, 0);
    EXPECT_NE(std::ranges::find(s.blocks.blocks, p.block, &Block::id),
              s.blocks.blocks.end());
  }
  ASSERT_FALSE(s.buildings.empty());
  for (auto &b : s.buildings) {
    auto parcel = std::ranges::find(s.parcels, b.parcel, &Parcel::id);
    ASSERT_NE(parcel, s.parcels.end());
    auto &boundary = parcel->buildable;
    for (auto p : b.footprint)
      for (unsigned i = 0; i < boundary.size(); ++i) {
        auto d = boundary[(i + 1) % boundary.size()] - boundary[i];
        EXPECT_GE(glm::dot(p - boundary[i], Point{-d.y, d.x}), -1e-5);
      }
    for (auto &other : s.buildings)
      if (b.id < other.id) {
        EXPECT_TRUE(separated(b.footprint, other.footprint) ||
                    separated(other.footprint, b.footprint));
      }
  }
  auto &first = s.buildings.front();
  auto center =
      std::accumulate(first.footprint.begin(), first.footprint.end(), Point{}) /
      double(first.footprint.size());
  EXPECT_EQ(probe(s, center).building, first.id);
  EXPECT_FALSE(buildingMesh(first, true).indices.empty());
  for (auto &net : s.utilities.networks) {
    ASSERT_FALSE(net.links.empty());
    EXPECT_GT(net.demand, 0);
    EXPECT_GE(net.served, 0);
    EXPECT_LE(net.served, net.demand + 1e-6);
    for (auto &edge : net.links) {
      EXPECT_GE(edge.flow, -1e-7);
      EXPECT_LE(edge.flow, edge.capacity + 1.e-6);
      if (net.kind == Utility::Drain) {
        EXPECT_GE(net.nodes.at(edge.from).elevation + 1e-7,
                  net.nodes.at(edge.to).elevation);
      }
    }
  }
  EXPECT_EQ(s.buildings.size(), s.utilities.interiors.size());
  // Check physical pipe radii on the generated network independently of
  // the generator's broad-phase basement clearance.
  const auto &runs = s.utilities.underground;
  for (auto &a : runs)
    if (a.kind != Space::Basement)
      for (auto &b : runs) {
        if (&a == &b)
          break;
        if (b.kind == Space::Basement || a.a == b.a || a.a == b.b ||
            a.b == b.a || a.b == b.b)
          continue;
        if (glm::any(glm::greaterThan(glm::min(a.a, a.b) - a.radius,
                                      glm::max(b.a, b.b) + b.radius)) ||
            glm::any(glm::greaterThan(glm::min(b.a, b.b) - b.radius,
                                      glm::max(a.a, a.b) + a.radius)))
          continue;
        EXPECT_GE(distanceSeg(a.a, a.b, b.a, b.b), a.radius + b.radius);
      }
  auto copy = generate(r);
  ASSERT_EQ(copy.graph.edges.size(), g.edges.size());
  for (unsigned i = 0; i < g.edges.size(); ++i) {
    EXPECT_EQ(copy.graph.edges[i].id, g.edges[i].id);
    EXPECT_EQ(copy.graph.edges[i].line, g.edges[i].line);
  }
  ASSERT_EQ(copy.buildings.size(), s.buildings.size());
  for (unsigned i = 0; i < s.buildings.size(); ++i) {
    EXPECT_EQ(copy.buildings[i].id, s.buildings[i].id);
    EXPECT_EQ(copy.buildings[i].footprint, s.buildings[i].footprint);
  }
  EXPECT_EQ(copy.pavement.streets.indices, s.pavement.streets.indices);
  for (unsigned i = 0; i < 4; ++i)
    EXPECT_EQ(copy.utilities.networks[i].served,
              s.utilities.networks[i].served);
}
INSTANTIATE_TEST_SUITE_P(Planet, SettlementTerrain,
                         testing::Values("plain", "valley", "coast", "hills",
                                         "mountain", "irregular", "flood",
                                         "cold", "bay"));
TEST(Settlement, VersionAndExclusion) {
  auto c = scenario("plain");
  auto h = c.key();
  auto other = c;
  other.world.id = 2;
  other.world.seed -= 0x9e3779b97f4a7c15ULL;
  EXPECT_NE(other.key(), h);
  c.generator = 1;
  EXPECT_THROW(c.key(), std::invalid_argument);
  c.generator = 2;
  c.configuration++;
  EXPECT_NE(c.key(), h);
  c.configuration--;
  c.settlement++;
  EXPECT_NE(c.key(), h);
  c.environment++;
  EXPECT_THROW(c.key(), std::invalid_argument);
  c = scenario("plain");
  c.anchor = planet::geographic(0., 0.);
  // Find an open ocean anchor without assuming a precomputed sea mask.
  for (int i = 0; i < 50; ++i) {
    auto u = planet::geographic(0., i * .12);
    if (planet::sample(c.world, u).water > .99) {
      c.anchor = u;
      break;
    }
  }
  auto s = selectSite(c);
  EXPECT_FALSE(s.chosen);
  for (auto &a : s.candidates)
    EXPECT_FALSE(a.rejected.empty());
}
TEST(Settlement, LayerOrderCancellationAndPersistence) {
  TaskSystem pool(2);
  ResourceManager resources(pool);
  Stream a(resources), b(resources);
  Request r{};
  r.config = scenario("plain");
  a.request(r);
  b.request(r);
  a.cancel();
  auto base = b.wait();
  ASSERT_FALSE(base->buildings.empty());
  Graph split = base->graph;
  auto west =
      pave(split, std::cref(*base->grid), [](Point p) { return p.x < 0; });
  auto east =
      pave(split, std::cref(*base->grid), [](Point p) { return p.x >= 0; });
  for (auto part :
       {&Pavement::streets, &Pavement::junctions, &Pavement::sidewalks})
    EXPECT_EQ((west.*part).indices.size() + (east.*part).indices.size(),
              (base->pavement.*part).indices.size());
  auto first = base->buildings.front();
  auto parcel = std::ranges::find(base->parcels, first.parcel, &Parcel::id);
  ASSERT_NE(parcel, base->parcels.end());
  r.layers = Lots;
  r.block = parcel->block;
  a.request(r);
  auto lots = a.wait();
  EXPECT_TRUE(lots->graph.edges.empty());
  EXPECT_EQ(lots->roadIds.at(parcel->edge), base->graph.edges[parcel->edge].id);
  r.layers = Buildings;
  a.request(r);
  auto local = a.wait();
  EXPECT_TRUE(local->graph.nodes.empty());
  EXPECT_TRUE(local->parcels.empty());
  auto same = std::ranges::find(local->buildings, first.id, &Building::id);
  ASSERT_NE(same, local->buildings.end());
  EXPECT_EQ(first.footprint, same->footprint);
  a.request(r);
  EXPECT_EQ(a.active(), local);
  r.block = 0;
  a.request(r);
  EXPECT_THROW(a.wait(), std::out_of_range);
  EXPECT_EQ(a.active(), local);
  r.block.reset();
  r.layers = Streets;
  a.request(r);
  r.layers = Districts;
  a.request(r);
  auto d = a.wait();
  EXPECT_FALSE(d->site.layout.districts.empty());
  EXPECT_FALSE(d->grid);
  auto path = std::filesystem::temp_directory_path() /
              ("omg-city-" + std::to_string(getpid()));
  std::filesystem::remove(path);
  auto edits = readChanges(path, r.config.key());
  auto stale = edits;
  appendChange(path, edits, first.parcel, {true, 0});
  EXPECT_THROW(appendChange(path, stale, first.parcel, {}), std::runtime_error);
  {
    std::ofstream out(path, std::ios::app);
    out << "partial";
  }
  r.edits = readChanges(path, r.config.key());
  EXPECT_EQ(r.edits, edits);
  r.layers = Buildings;
  a.request(r);
  EXPECT_EQ(a.wait()->buildings.size() + 1, base->buildings.size());
  appendChange(path, edits, first.parcel, {false, 0xff0000});
  r.edits = readChanges(path, r.config.key());
  a.request(r);
  EXPECT_EQ(a.wait()->buildings.front().facade, glm::vec3(1, 0, 0));
  EXPECT_THROW(readChanges(path, 42), std::runtime_error);
  auto migrated = readChanges(path, 42, [](Changes x, Id id) {
    x.base = id;
    return x;
  });
  auto dest = path.string() + ".migrated";
  auto saved = exportChanges(dest, migrated);
  EXPECT_EQ(saved, readChanges(dest, 42));
  EXPECT_THROW(exportChanges(dest, migrated), std::runtime_error);
  appendChange(dest, saved, first.parcel, {true, 0});
  EXPECT_TRUE(readChanges(dest, 42).parcels.at(first.parcel).demolished);
  EXPECT_EQ(readChanges(path, r.config.key()), edits);
  std::filesystem::remove(dest);
  {
    std::ofstream out(path, std::ios::app);
    out << "corrupt\n";
  }
  EXPECT_THROW(readChanges(path, r.config.key()), std::runtime_error);
  std::filesystem::remove(path);
}
} // namespace
} // namespace omg::city
