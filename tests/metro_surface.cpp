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
  unsigned pairs = 0, seas = 0, channels = 0, banks = 0;
  for (auto key : {"xiangzhou", "guilin", "guangzhou", "shenzhen"}) {
    SCOPED_TRACE(key);
    auto p = plan(study(key));
    SurveySurface surface(p);
    std::map<unsigned, Mesh> meshes;
    auto border = [&](unsigned cell, Point a, Point b) {
      auto [it, inserted] = meshes.try_emplace(cell);
      if (inserted)
        surface.append(it->second, p, cell);
      std::vector<Vertex> result;
      auto u = glm::normalize(b - a);
      for (auto &vertex : it->second.vertices) {
        auto d = Point(vertex.position) - a;
        if (std::abs(glm::dot(d, Point{-u.y, u.x})) < .01)
          result.push_back(vertex);
      }
      std::ranges::sort(result, {}, [&](const Vertex &v) {
        return glm::dot(Point(v.position) - a, u);
      });
      return result;
    };
    auto wet = [](const Neighborhood &cell) {
      return cell.terrain == GroundType::River ||
             cell.terrain == GroundType::Wetland ||
             cell.terrain == GroundType::Ocean ||
             (cell.pattern == Pattern::Outside && cell.incision >= .9625);
    };
    for (unsigned i = 0; i < p.cells.size(); ++i) {
      auto &c = p.cells[i];
      for (unsigned edge : {1u, 2u}) {
        auto j = p.neighbor(i, edge);
        if (j == none)
          continue;
        auto &other = p.cells[j];
        if ((!wet(c) && !wet(other)) || (c.terrain == GroundType::Ocean &&
                                         other.terrain == GroundType::Ocean))
          continue;
        auto a = c.corners[edge], b = c.corners[(edge + 1) % 4];
        auto x = border(i, a, b), y = border(j, a, b);
        SCOPED_TRACE(i);
        SCOPED_TRACE(j);
        ASSERT_GE(x.size(), 2u);
        ASSERT_EQ(x.size(), y.size());
        // Compare a shared corner with the source field, independent of
        // which incident patch supplied its mesh or how finely it was cut.
        auto site = planet::sample(p.world, p.up(a));
        if (site.height == 0. || site.incision >= .9625f) {
          ASSERT_GE(x.front().metalRough.x, .5f - 1.e-5f);
        } else {
          ASSERT_LE(x.front().metalRough.x, .5f + 1.e-5f);
          ++banks;
        }
        for (unsigned k = 0; k < x.size(); ++k) {
          ASSERT_FLOAT_EQ(x[k].metalRough.y, 2.f);
          ASSERT_LT(glm::distance(x[k].position, y[k].position), .005f);
          ASSERT_LT(glm::distance(x[k].normal, y[k].normal), 1.e-5f);
          ASSERT_LT(glm::distance(x[k].tangent, y[k].tangent), 1.e-5f);
          ASSERT_LT(glm::distance(x[k].albedo, y[k].albedo), 1.e-5f);
          ASSERT_LT(glm::distance(x[k].metalRough, y[k].metalRough), 1.e-5f);
          ASSERT_LT(glm::distance(x[k].uv, y[k].uv), .005f);
          if (x[k].metalRough.x > .5f) {
            if (x[k].position.z == 0.)
              ++seas;
            else
              ++channels;
          }
        }
        ++pairs;
      }
    }
    auto horizon = surface.surroundings(p);
    EXPECT_NO_THROW(horizon.finalize());
  }
  EXPECT_GT(pairs, 1000u);
  EXPECT_GT(seas, 10u);
  EXPECT_GT(channels, 10u);
  EXPECT_GT(banks, 10u);
}
TEST(MetroSurface, HorizonRefinementKeepsOneAnnulus) {
  auto p = plan(study("xiangzhou"));
  auto mesh = SurveySurface(p).surroundings(p);
  mesh.finalize();
  std::map<std::pair<unsigned, unsigned>, unsigned> edges;
  for (unsigned i = 0; i < mesh.indices.size(); i += 3) {
    auto at = [&](unsigned j) { return mesh.indices[i + j % 3]; };
    auto a = mesh.vertices[at(0)].position;
    auto b = mesh.vertices[at(1)].position;
    auto c = mesh.vertices[at(2)].position;
    ASSERT_GT(glm::cross(b - a, c - a).z, 0.f);
    for (unsigned k = 0; k < 3; ++k)
      ASSERT_LE(++edges[std::minmax(at(k), at(k + 1))], 2u);
  }
  // A crack between coarse and fine radial strips opens an extra boundary.
  EXPECT_EQ(mesh.vertices.size() + mesh.indices.size() / 3, edges.size());
}
TEST(MetroSurface, RiparianGroundRespondsToMoistureAndParkFrontages) {
  auto p = plan(study("guangzhou"));
  // Sample the dry parts of real river patches next to a planned park,
  // including both ordinary and bridge-refined edges.
  std::vector<unsigned> banks;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    if (p.cells[i].terrain != GroundType::River)
      continue;
    for (unsigned edge = 0; edge < 4; ++edge) {
      auto j = p.neighbor(i, edge);
      if (j != none && std::ranges::any_of(p.blocksOf(j), [](const Block &b) {
            return b.space == Space::WaterfrontPark;
          })) {
        banks.push_back(i);
        break;
      }
    }
  }
  ASSERT_GT(banks.size(), 20u);
  auto sample = [&] {
    SurveySurface surface(p);
    Mesh m;
    for (auto i : banks)
      surface.append(m, p, i);
    return m;
  };
  auto reference = sample();
  auto moisture = p.region.features.moisture;
  p.region.features.moisture = 0.;
  auto dry = sample();
  p.region.features.moisture = moisture;
  for (auto &b : p.blocks)
    if (b.space == Space::WaterfrontPark)
      b.space = Space::Plaza;
  auto paved = sample();
  ASSERT_EQ(dry.indices, reference.indices);
  ASSERT_EQ(paved.indices, reference.indices);
  ASSERT_EQ(dry.vertices.size(), reference.vertices.size());
  ASSERT_EQ(paved.vertices.size(), reference.vertices.size());
  unsigned land = 0, green = 0, shaded = 0, frontage = 0;
  for (unsigned i = 0; i < reference.vertices.size(); ++i) {
    auto &v = reference.vertices[i];
    for (auto other : {&dry.vertices[i], &paved.vertices[i]}) {
      ASSERT_EQ(v.position, other->position);
      ASSERT_EQ(v.normal, other->normal);
      ASSERT_EQ(v.metalRough, other->metalRough);
    }
    if (v.metalRough.x > 0.f)
      continue;
    ++land;
    green += v.albedo.g - v.albedo.r > .055f;
    shaded += dry.vertices[i].albedo.g > v.albedo.g + .005f;
    frontage += paved.vertices[i].albedo.r > v.albedo.r + .005f;
  }
  EXPECT_GT(land, 1000u);
  EXPECT_GT(green, land * .9);
  EXPECT_GT(shaded, land * .6);
  EXPECT_GT(frontage, land * .3);
}
TEST(MetroSurface, WetClimateLeavesUnvegetatedMarineSandExposed) {
  auto p = plan(study("xiangzhou"));
  auto coast = [&](double moisture) {
    p.region.features.moisture = moisture;
    SurveySurface surface(p);
    Mesh m;
    for (unsigned i = 0; i < p.cells.size(); ++i)
      if (p.cells[i].terrain == GroundType::Wetland)
        surface.append(m, p, i);
    return m;
  };
  auto dry = coast(0.), wet = coast(1.);
  ASSERT_EQ(dry.vertices.size(), wet.vertices.size());
  unsigned sand = 0;
  for (unsigned i = 0; i < wet.vertices.size(); ++i) {
    auto &v = wet.vertices[i];
    if (v.metalRough.x >= .5f)
      continue;
    auto s = planet::sample(p.world, p.up(Point(v.position)));
    if (s.sand > .9f && s.vegetation == 0.f) {
      ASSERT_EQ(v.albedo, dry.vertices[i].albedo);
      ++sand;
    }
  }
  EXPECT_GT(sand, 100u);
}
} // namespace
} // namespace omg::city::metro
