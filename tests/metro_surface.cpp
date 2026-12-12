#include "game/runtime/metro_surface.hpp"
#include "engine/settlement/metro/stream.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <map>

namespace omg::city::metro {
namespace {
// Intersect the submitted triangle surfaces, not the analytical height formula.
std::optional<double> rendered(const Mesh &m, Point q) {
  for (unsigned j = 0; j < m.indices.size(); j += 3) {
    auto a = glm::dvec3(m.vertices[m.indices[j]].position);
    auto b = glm::dvec3(m.vertices[m.indices[j + 1]].position);
    auto c = glm::dvec3(m.vertices[m.indices[j + 2]].position);
    auto t =
        glm::inverse(glm::dmat2(Point(b - a), Point(c - a))) * (q - Point(a));
    if (t.x >= -1.e-4 && t.y >= -1.e-4 && t.x + t.y <= 1.0001)
      return a.z + t.x * (b.z - a.z) + t.y * (c.z - a.z);
  }
  return {};
}
TEST(MetroSurface, DeckClearsChannelAcrossSurveyPages) {
  for (auto key : {"xiangzhou", "guilin", "guangzhou"}) {
    SCOPED_TRACE(key);
    auto p = plan(study(key));
    SpatialIndex index(p);
    SurveySurface surface(p);
    std::map<unsigned, Mesh> meshes;
    auto mesh = [&](unsigned i) -> const Mesh & {
      auto [it, inserted] = meshes.try_emplace(i);
      if (inserted) {
        surface.append(it->second, p, i);
        it->second.finalize();
      }
      return it->second;
    };
    unsigned probes = 0;
    double least = 1.e10;
    for (auto &l : p.links) {
      if (l.deck.empty())
        continue;
      for (unsigned k = 0; k < l.deck.size(); ++k) {
        auto d = l.deck[k];
        auto u = glm::normalize(Point(l.deck.back() - l.deck.front()));
        for (double side : {-8., 0., 8.}) {
          auto q = Point(d) + Point(-u.y, u.x) * side;
          auto cell = index.locate(p, q);
          ASSERT_NE(cell, none);
          auto bottom = rendered(mesh(cell), q);
          ASSERT_TRUE(bottom) << l.a << ' ' << k << ' ' << cell;
          // The actual lip meets a bank junction following the local crossfall.
          double z = k == 0                   ? pavement(p, l.a, q)
                     : k + 1 == l.deck.size() ? pavement(p, l.b, q)
                                              : d.z;
          least = std::min(least, z + .16 - *bottom);
          ++probes;
        }
      }
    }
    EXPECT_GT(probes, 100u);
    EXPECT_GT(least, .01);
  }
}
TEST(MetroSurface, IndependentlyTessellatedEdgesHaveMatchingVertices) {
  auto p = plan(study("xiangzhou"));
  SurveySurface surface(p);
  auto border = [&](unsigned cell, Point a, Point b) {
    Mesh m;
    surface.append(m, p, cell);
    std::vector<glm::vec3> result;
    auto u = glm::normalize(b - a);
    for (auto &v : m.vertices) {
      auto d = Point(v.position) - a;
      if (std::abs(glm::dot(d, Point{-u.y, u.x})) < .01)
        result.push_back(v.position);
    }
    std::ranges::sort(result, {},
                      [&](auto q) { return glm::dot(Point(q) - a, u); });
    return result;
  };
  unsigned pairs = 0;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (c.terrain != GroundType::River && c.terrain != GroundType::Wetland)
      continue;
    for (unsigned edge = 0; edge < 4; ++edge) {
      auto j = p.neighbor(i, edge);
      if (j == none)
        continue;
      auto a = c.corners[edge], b = c.corners[(edge + 1) % 4];
      auto x = border(i, a, b), y = border(j, a, b);
      ASSERT_GE(x.size(), 2u);
      ASSERT_EQ(x.size(), y.size());
      for (unsigned k = 0; k < x.size(); ++k)
        ASSERT_LT(glm::distance(x[k], y[k]), .005f) << i << ' ' << j;
      ++pairs;
    }
  }
  EXPECT_GT(pairs, 10u);
  auto horizon = surface.surroundings(p);
  EXPECT_NO_THROW(horizon.finalize());
}
} // namespace
} // namespace omg::city::metro
