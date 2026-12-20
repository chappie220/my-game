#include "game/runtime/highway_slice.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <iostream>

namespace omg::planet {
namespace {
using D = glm::dvec3;
namespace r = physics::rigid;
using city::Crossing;
using city::HighwayPage;
using city::HighwayStation;

D across(const HighwayStation &n) {
  return glm::normalize(glm::cross(n.tangent, n.up));
}

HighwayGeometry geometry(const city::GlobalPlan &p, const HighwayPage &page) {
  auto &line = p.transport.highways->routes[page.route];
  return buildHighway(p.config.world,
                      {line.edge.id, line.edge.road, line.nodes,
                       line.structures, page.first, page.last, false, 0., 1.});
}

void triangles(const HighwayGeometry &g) {
  auto &m = g.mesh;
  for (unsigned i = 0; i < m.indices.size(); i += 3) {
    auto &a = m.vertices.at(m.indices[i]);
    auto &b = m.vertices.at(m.indices[i + 1]);
    auto &c = m.vertices.at(m.indices[i + 2]);
    auto n = glm::cross(b.position - a.position, c.position - a.position);
    if (!(glm::length(n) > 0 && std::isfinite(glm::length(n))))
      FAIL() << "degenerate face " << i;
    if (a.metalRough.y == 45 &&
        !(glm::dot(D(n), g.origin) > 0. &&
          glm::dot(D(a.normal), glm::normalize(g.origin)) > .98))
      FAIL() << "inverted asphalt " << i;
  }
}

// Use uploaded metric UVs to walk the pavement in draw order. No segment
// may overlap the preceding segment, including at the cube-face transition.
void seams(const city::GlobalPlan &p, unsigned middle) {
  auto &net = *p.transport.highways;
  auto &line = net.routes[net.pages[middle].route];
  std::vector<HighwayGeometry> backwards;
  for (unsigned i : {middle + 1, middle, middle - 1})
    backwards.push_back(geometry(p, net.pages[i]));
  double error = 0.;
  for (unsigned i : {middle - 1, middle, middle + 1}) {
    auto &page = net.pages[i];
    auto g = geometry(p, page);
    triangles(g);
    auto &other = backwards[middle + 1 - i];
    ASSERT_EQ(other.origin, g.origin);
    ASSERT_EQ(other.mesh.indices, g.mesh.indices);
    ASSERT_EQ(other.collision.size(), g.collision.size());
    for (unsigned j = 0; j < g.collision.size(); ++j) {
      auto &a = other.collision[j], &b = g.collision[j];
      if (a.a != b.a || a.b != b.b || a.c != b.c || a.feature != b.feature)
        FAIL() << "collision order " << j;
    }
    auto &v = g.mesh.vertices;
    ASSERT_EQ(v.size(), other.mesh.vertices.size());
    float start = float(line.nodes[page.first].distance);
    std::array<D, 2> last;
    for (unsigned j = 0; j < v.size(); ++j) {
      auto &b = other.mesh.vertices[j];
      auto &a = v[j];
      if (b.position != a.position || b.normal != a.normal ||
          b.tangent != a.tangent || b.uv != a.uv || b.albedo != a.albedo ||
          b.metalRough != a.metalRough)
        FAIL() << "vertex order " << j;
      if (a.metalRough.y != 45 || a.uv.x > 0 ||
          v.at(j + 1).metalRough.y != 45 || v[j + 1].uv.x < 0)
        continue;
      ASSERT_EQ(a.uv.y, start);
      ASSERT_EQ(v[j + 1].uv.y, start);
      ASSERT_GT(v[j + 2].uv.y, start);
      start = v[j + 2].uv.y;
      ASSERT_EQ(v[j + 3].uv.y, start);
      last = {g.origin + D(v[j + 3].position), g.origin + D(v[j + 2].position)};
    }
    ASSERT_EQ(start, float(line.nodes[page.last].distance));
    if (i < middle + 1) {
      auto &next = backwards[middle - i];
      auto &shared = line.nodes[page.last];
      for (unsigned side = 0; side < 2; ++side) {
        auto &ref = next.mesh.vertices.at(side);
        ASSERT_EQ(ref.uv.y, start);
        double x = side ? shared.halfWidth : -shared.halfWidth;
        ASSERT_EQ(ref.uv.x, float(x));
        error = std::max(
            error, glm::distance(last[side], next.origin + D(ref.position)));
        EXPECT_LT(
            glm::distance(last[side], shared.position + x * across(shared)),
            .001);
      }
    }
  }
  EXPECT_LT(error, .001);
  std::cout << "cube_join_mm=" << error * 1000. << std::endl;
}

void structures(const city::GlobalPlan &p, unsigned road,
                const city::Structure &s) {
  auto &net = *p.transport.highways;
  auto &w = p.config.world;
  auto &line = net.routes[road];
  auto &nodes = line.nodes;
  auto start = nodes[s.first].distance;
  unsigned piers = 0, checks = 0;
  double clearance = 1.e9;
  for (auto &page : net.pages) {
    if (page.route != road || page.first >= s.last || page.last <= s.first)
      continue;
    auto g = geometry(p, page);
    triangles(g);
    auto chunk = r::cook({w.id, line.edge.id}, 1, {g.origin}, g.collision);
    for (unsigned i = std::max(page.first, s.first);
         i < std::min(page.last, s.last); ++i) {
      auto &a = nodes[i], &b = nodes[i + 1];
      double length = b.distance - a.distance;
      auto n = unsigned(std::ceil(length / 6.));
      if (s.kind == Crossing::Tunnel) {
        for (unsigned j = 0; j < n; ++j) {
          double t = (j + .5) / n;
          D up = glm::normalize(glm::mix(a.up, b.up, t));
          D right = glm::normalize(glm::mix(across(a), across(b), t));
          for (double lane : {-.78, -.32, .32, .78}) {
            D x = glm::mix(a.position, b.position, t) +
                  right * (a.halfWidth * lane);
            auto deck = r::raycastChunk(*chunk, {x + up, -up, 2.});
            auto vault = r::raycastChunk(*chunk, {x + up, up, 9.});
            ASSERT_TRUE(deck && vault);
            ASSERT_GT(glm::dot(deck->normal, up), .98);
            ASSERT_LT(glm::dot(vault->normal, up), -.2);
            clearance = std::min(clearance, deck->distance + vault->distance);
            ++checks;
          }
        }
        continue;
      }
      if (roadSample(w, b.up).channel()) {
        // Approach the bearing station along the incoming box girder.
        // Test its actual bottom, away from the top face and the pier cap.
        auto origin = glm::mix(b.position,a.position,.00001);
        auto soffit = r::raycastChunk(*chunk, {origin - b.up * (city::girderDepth + .01), b.up, .02});
        ASSERT_TRUE(soffit);
        ASSERT_NEAR(soffit->distance, .01, .0001);
        double gap = glm::length(b.position) - w.radius - sample(w,b.up).height - city::girderDepth;
        EXPECT_GE(gap, city::channelHeadroom - 1.e-6);
        clearance = std::min(clearance, gap);
        ++checks;
      }
      for (unsigned k = 1; k < s.spans; ++k) {
        auto d = start + k * s.span;
        if (d < a.distance || d >= b.distance)
          continue;
        double t = (d - a.distance) / length;
        D c = glm::mix(a.position, b.position, t);
        D up = glm::normalize(c);
        auto bed = up * (w.radius + sample(w, up).height);
        auto base = r::raycastChunk(*chunk, {bed - up * 300., up, 300.});
        ASSERT_TRUE(base) << "floating pier at station " << d;
        ASSERT_LT(glm::dot(base->normal, up), -.99);
        auto underside = r::raycastChunk(*chunk, {c - 3. * up, up, 3.});
        ASSERT_TRUE(underside);
        ++piers;
      }
    }
  }
  ASSERT_GT(checks, 0u);
  if (s.kind == Crossing::Tunnel) {
    EXPECT_GE(clearance, 5.);
    std::cout << "bore_probes=" << checks << " headroom_m=" << clearance
              << std::endl;
  } else {
    EXPECT_EQ(piers, s.spans - 1);
    EXPECT_NEAR(clearance, s.clearance, 1.e-6);
    std::cout << "pier_footings=" << piers << " river_clearance_m=" << clearance
              << std::endl;
  }
}

TEST(PlanetHighwayRuntime, CrossFaceSectionsAndStructureClearance) {
  auto p = city::planSettlements();
  city::planHighways(p);
  auto &net = *p.transport.highways;
  bool cube = false, river = false, tunnel = false, fill = false;
  for (unsigned k = 1; k + 1 < net.pages.size(); ++k) {
    const auto &page = net.pages[k];
    auto &route = net.routes[page.route];
    auto &nodes = route.nodes;
    if (route.edge.road != city::Road::Highway)
      continue;
    if (!cube && page.first && page.last + 1 < nodes.size() &&
        locate(nodes[page.first].up, 0).face !=
            locate(nodes[page.last].up, 0).face) {
      seams(p, k);
      cube = true;
    }
    if (!fill && nodes[page.first + 1].incoming == Crossing::Surface &&
        nodes[page.first].incoming == Crossing::Surface) {
      auto g = geometry(p, page);
      auto &a = nodes[page.first];
      auto chunk = r::cook({p.config.world.id, route.edge.id}, 1, {g.origin},
                           g.collision);
      D up = glm::normalize(a.position);
      for (double side : {-1., 1.}) {
        D x = a.position + side * (a.halfWidth + 2.99) * across(a);
        auto toe = r::raycastChunk(*chunk, {x + up, -up, 500.});
        ASSERT_TRUE(toe);
        auto dir = glm::normalize(toe->point);
        ASSERT_LT(glm::length(toe->point) - p.config.world.radius,
                  sample(p.config.world, dir).height);
      }
      fill = true;
    }
    if (!river || !tunnel)
      for (auto &s : route.structures) {
        if (s.first < page.first || s.first >= page.last || s.meters > 4000.)
          continue;
        if (!river && s.kind == Crossing::RiverBridge && s.spans >= 4) {
          structures(p, page.route, s);
          river = true;
        }
        if (!tunnel && s.kind == Crossing::Tunnel && s.meters > 500.) {
          structures(p, page.route, s);
          tunnel = true;
        }
      }
    if (cube && river && tunnel && fill)
      break;
  }
  EXPECT_TRUE(cube && river && tunnel && fill);
}
} // namespace
} // namespace omg::planet
