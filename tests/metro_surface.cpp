#include "game/runtime/metro_surface.hpp"
#include "engine/settlement/metro/stream.hpp"
#include "game/runtime/metro_groves.hpp"
#include "game/runtime/metro_streetscape.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <map>
#include <ranges>

namespace omg::city::metro {
namespace {
struct Hit {
  double height, water;
};
// Intersect the submitted triangle surfaces, including the water interpolant.
std::optional<Hit> rendered(const Mesh &m, Point q) {
  for (unsigned j = 0; j < m.indices.size(); j += 3) {
    auto a = glm::dvec3(m.vertices[m.indices[j]].position);
    auto b = glm::dvec3(m.vertices[m.indices[j + 1]].position);
    auto c = glm::dvec3(m.vertices[m.indices[j + 2]].position);
    auto t =
        glm::inverse(glm::dmat2(Point(b - a), Point(c - a))) * (q - Point(a));
    if (t.x >= -1.e-4 && t.y >= -1.e-4 && t.x + t.y <= 1.0001) {
      auto at = [&](unsigned k) {
        const auto &v = m.vertices[m.indices[j + k]];
        return glm::dvec2(v.position.z, v.metalRough.x);
      };
      auto hit = at(0) + t.x * (at(1) - at(0)) + t.y * (at(2) - at(0));
      return Hit{hit.x, hit.y};
    }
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
          least = std::min(least, z + .16 - bottom->height);
          ++probes;
        }
      }
    }
    EXPECT_GT(probes, 100u);
    EXPECT_GT(least, .01);
  }
}
TEST(MetroSurface, ChannelsAndDryBanksSurviveOutsideSurveyAndAcrossRim) {
  // Transects in chart metres. Derive each axis from the planet, so a
  // painted strip or widening a river to the entire cell fails on its banks.
  struct Reach {
    const char *key;
    Point start, end, across;
  };
  for (const Reach &reach : {
           Reach{"nanning", {86200., -16900.}, {86200., -33900.}, {1., 0.}},
           Reach{"cold-coast", {-22200., 8400.}, {-25100., 15300.}, {1., 0.}},
           Reach{"guangzhou", {57000., 17400.}, {63000., 17400.}, {0., 1.}},
       }) {
    SCOPED_TRACE(reach.key);
    // Preserve the originally observed channel in the temperate chart even
    // after selecting a warmer seed for the subtropical population study.
    auto chart = study("xiangzhou");
    if (std::string_view(reach.key) == "cold-coast") {
      chart.seed = 74821;
      chart.region = 1515;
    } else
      chart = study(reach.key);
    auto p = plan(chart);
    SpatialIndex index(p);
    SurveySurface surface(p);
    auto horizon = surface.surroundings(p);
    std::map<unsigned, Mesh> cells;
    auto sample = [&](Point q) {
      auto i = index.locate(p, q);
      if (i == none)
        return rendered(horizon, q);
      auto [it, inserted] = cells.try_emplace(i);
      if (inserted)
        surface.append(it->second, p, i);
      return rendered(it->second, q);
    };
    for (int j = 0; j <= 64; ++j) {
      SCOPED_TRACE(j);
      auto mid = glm::mix(reach.start, reach.end, j / 64.);
      int left = 1800, right = -1800;
      for (int x = -1800; x <= 1800; x += 20) {
        auto q = mid + reach.across * double(x);
        if (planet::sample(p.world, p.up(q)).incision >= .9625f) {
          left = std::min(left, x);
          right = x;
        }
      }
      ASSERT_GT(right, left);
      for (int x : {left - 160, (left + right) / 2, right + 160}) {
        auto q = mid + reach.across * double(x);
        auto s = planet::sample(p.world, p.up(q));
        bool wet = x > left && x < right;
        ASSERT_EQ(s.incision >= .9625f, wet);
        auto hit = sample(q);
        ASSERT_TRUE(hit);
        EXPECT_EQ(hit->water >= .5, wet) << q.x << ' ' << q.y;
      }
    }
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
  SurveySurface surface(p);
  auto mesh = surface.surroundings(p);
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

  // Check both sides of the inner boundary, including the last-to-first
  // sector. Adjacent survey cells may request different tessellation.
  std::map<std::pair<float, float>, unsigned> boundary;
  for (auto [pair, count] : edges)
    if (count == 1)
      for (auto id : {pair.first, pair.second}) {
        auto q = mesh.vertices[id].position;
        boundary[{q.x, q.y}] = id;
      }
  unsigned segments = 0;
  for (unsigned i = 0; i < p.cells.size(); ++i)
    for (unsigned k = 0; k < 4; ++k) {
      if (p.neighbor(i, k) != none)
        continue;
      Mesh cell;
      surface.append(cell, p, i);
      auto a = p.cells[i].corners[k];
      auto axis = glm::normalize(p.cells[i].corners[(k + 1) % 4] - a);
      std::vector<std::pair<double, unsigned>> rim;
      for (auto &v : cell.vertices) {
        auto delta = Point(v.position) - a;
        if (std::abs(glm::dot(delta, Point(-axis.y, axis.x))) > .01)
          continue;
        auto it = boundary.find({v.position.x, v.position.y});
        ASSERT_NE(it, boundary.end());
        const auto &other = mesh.vertices[it->second];
        ASSERT_EQ(v.position, other.position);
        ASSERT_EQ(v.normal, other.normal);
        ASSERT_EQ(v.albedo, other.albedo);
        ASSERT_EQ(v.metalRough, other.metalRough);
        rim.emplace_back(glm::dot(delta, axis), it->second);
      }
      ASSERT_GE(rim.size(), 2u);
      std::ranges::sort(rim);
      for (unsigned j = 1; j < rim.size(); ++j) {
        auto edge = std::minmax(rim[j - 1].second, rim[j].second);
        ASSERT_EQ(edges.at(edge), 1u);
        ++segments;
      }
    }
  EXPECT_GT(segments, 4 * p.side);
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

TEST(MetroSurface, OrchardsAndWoodlandUseStableRootsOnDrySubmittedTriangles) {
  CityModel city(plan(study("doumen")), {}, false);
  const auto &p = city.plan;
  auto trees = [&](unsigned i) {
    const auto &cell = p.cells[i];
    auto selection = city.index.select(p, cell.center, 2., {.pages = 1});
    ASSERT_EQ(selection.size(), 1u);
    ASSERT_EQ(selection.front().cell, i);
    EXPECT_EQ(selection.front().lod, Lod::Building);
    auto page = cell.pattern == Pattern::Outside ? Page{} : generate(p, i);
    page.cell = i;
    Mesh surface, plots, medium;
    city.surface.append(surface, p, i);
    Canopy close, far;
    groves(plots, close, city, page, selection.front());
    groves(medium, far, city, page, {i, Lod::Neighborhood});
    EXPECT_GE(close.trees.size(), 60u);
    ASSERT_EQ(close.trees.size(), far.trees.size());
    double planted = 0.;
    for (unsigned k = 0; k < plots.indices.size(); k += 3) {
      auto point = [&](unsigned offset) {
        return glm::dvec3(plots.vertices[plots.indices[k + offset]].position);
      };
      auto a = point(0), b = point(1), c = point(2);
      planted += .5 * glm::cross(b - a, c - a).z;
    }
    auto garden = cell.rural == RuralUse::Garden;
    if (garden) {
      // No tree or tea row can consume the central track and headlands.
      double fields = 0.;
      for (auto &field : page.fields)
        fields += field.area;
      EXPECT_NEAR(planted, fields, fields * .00005);
      EXPECT_LT(planted, cell.area);
    }
    for (unsigned k = 0; k < close.trees.size(); ++k) {
      auto &tree = close.trees[k], &proxy = far.trees[k];
      EXPECT_EQ(tree.id, proxy.id);
      EXPECT_EQ(tree.root, proxy.root);
      EXPECT_EQ(tree.height, proxy.height);
      EXPECT_EQ(tree.radius, proxy.radius);
      EXPECT_FALSE(std::isfinite(proxy.distance));
      auto q = Point(tree.root);
      auto at = rendered(surface, q);
      ASSERT_TRUE(at);
      EXPECT_LE(at->water, .13);
      EXPECT_NEAR(tree.root.z, at->height + (garden ? .16 : 0.), .01);
      for (auto j : city.index.streets[i]) {
        auto &s = p.streets[j];
        auto a = p.nodes[s.a].point, v = p.nodes[s.b].point - a;
        double t = std::clamp(glm::dot(q - a, v) / glm::dot(v, v), 0., 1.);
        EXPECT_GT(glm::distance(q, a + v * t), tree.radius + .5 * s.width);
      }
    }
    close.append(plots);
    EXPECT_LE(plots.vertices.size(), Canopy::limit);
    EXPECT_NO_THROW(plots.finalize());
    auto visual = geometry(city, selection.front());
    EXPECT_GE(visual.trees, close.trees.size());
    EXPECT_FALSE(visual.mesh.indices.empty());
  };
  unsigned garden = none, inside = none, outside = none;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (c.rural == RuralUse::Garden && c.node != none)
      garden = i;
    if (c.canopy < .75f || c.node != none || !city.index.streets[i].empty())
      continue;
    if (c.pattern == Pattern::Outside)
      outside = i;
    if (c.rural == RuralUse::Woodland)
      inside = i;
  }
  for (auto i : {garden, inside, outside}) {
    ASSERT_NE(i, none);
    ASSERT_NO_FATAL_FAILURE(trees(i));
    if (i != garden) {
      auto far = city.index.select(p, p.cells[i].center, 1900.);
      EXPECT_FALSE(std::ranges::contains(far, i, &Selection::cell));
    }
  }
}

TEST(MetroSurface, DistrictParksRetainTheirPathsAndNeighborhoodTreeRoots) {
  CityModel city(plan(study("xiangzhou")), {}, false);
  const auto &p = city.plan;
  unsigned parks = 0, trees = 0;
  for (unsigned i = 0; i < p.cells.size() && parks < 18; ++i) {
    auto &c = p.cells[i];
    if (!c.built() || !c.totals.publicSpace)
      continue;
    auto page = generate(p, i);
    Mesh garden, streets;
    Canopy far, local;
    streetscape(garden, p, page, {}, {}, 0., far);
    if (far.trees.empty())
      continue;
    streetscape(streets, p, page, city.index.streets[i], {}, 0., local);
    for (auto &tree : far.trees) {
      auto match = std::ranges::find(local.trees, tree.id, &Canopy::Tree::id);
      ASSERT_NE(match, local.trees.end());
      EXPECT_EQ(match->root, tree.root);
      EXPECT_EQ(match->height, tree.height);
      EXPECT_EQ(match->leaves, tree.leaves);
    }
    // Check the published mesh too. A flat green quad would drop both
    // paths and planting even if the planting helper alone agreed.
    auto district = geometry(city, {i, Lod::District});
    EXPECT_GE(district.trees, far.trees.size());
    ASSERT_FALSE(garden.vertices.empty());
    for (auto &v : garden.vertices) {
      auto position = glm::vec3(project(p, Point(v.position), v.position.z));
      ASSERT_TRUE(std::ranges::contains(district.mesh.vertices, position,
                                        &Vertex::position));
    }
    trees += far.trees.size();
    ++parks;
  }
  EXPECT_EQ(parks, 18u);
  EXPECT_GT(trees, 80u);
}
TEST(MetroSurface, DryRiverMarginsRecruitAcrossTheSurveyWithoutTakingLand) {
  for (auto key : {"guangzhou", "xiangzhou"}) {
    SCOPED_TRACE(key);
    CityModel city(plan(study(key)), {}, false);
    auto &p = city.plan;
    auto woodland = p.continuity.woodland;
    // Probe dry and submerged parts of real crossings, including bridge
    // segments owned by a distant bank. Also sample the outer chart.
    std::map<unsigned, Mesh> banks;
    auto sample = [&](unsigned i) {
      const auto &c = p.cells[i];
      if (c.built() || c.pattern == Pattern::Farmland || c.canopy >= .04f ||
          c.frozenSoil || c.vegetation < .18f || !city.index.streets[i].empty())
        return;
      Mesh m;
      city.surface.append(m, p, i);
      auto dry = std::ranges::count_if(
          m.vertices, [](const Vertex &v) { return v.metalRough.x < .05f; });
      if (dry > .25 * m.vertices.size() &&
          std::ranges::any_of(m.vertices, [](const Vertex &v) {
            return v.metalRough.x >= .5f;
          }))
        banks.emplace(i, std::move(m));
    };
    for (const auto &link : p.links) {
      if (link.deck.empty())
        continue;
      auto [a, b] = std::minmax(link.a, link.b);
      unsigned step = a % p.side == b % p.side ? p.side : 1;
      for (unsigned i = a + step; i < b; i += step)
        sample(i);
      if (banks.size() >= 4)
        break;
    }
    ASSERT_FALSE(banks.empty());
    auto inside = banks.size();
    for (unsigned i = 0; i < p.cells.size() && banks.size() < inside + 2; ++i) {
      const auto &c = p.cells[i];
      if (c.pattern == Pattern::Outside && c.incision >= .9625 &&
          c.terrain != GroundType::Ocean)
        sample(i);
    }
    ASSERT_GT(banks.size(), inside);
    auto near = [&](unsigned i) {
      return city.index.select(p, p.cells[i].center, 2., {.pages = 1});
    };
    auto grow = [&](unsigned i, Lod lod) {
      Page page;
      page.cell = i;
      Mesh m;
      Canopy out;
      groves(m, out, city, page, {i, lod, p.cells[i].center});
      return out;
    };
    unsigned wet = none;
    for (unsigned i = 0; i < p.cells.size(); ++i) {
      const auto &c = p.cells[i];
      // Even sparsely vegetated sand bars that qualify for a page must
      // provide some actual cover under the reference climates.
      if (city.index.banks[i] && c.vegetation < .25f) {
        EXPECT_FALSE(grow(i, Lod::Neighborhood).trees.empty()) << i;
      }
      if (wet != none || c.terrain != GroundType::River ||
          !city.index.streets[i].empty())
        continue;
      Mesh m;
      city.surface.append(m, p, i);
      if (std::ranges::all_of(m.vertices, [](const Vertex &v) {
            return v.metalRough.x >= .5f;
          }))
        wet = i;
    }
    ASSERT_NE(wet, none);
    EXPECT_FALSE(std::ranges::contains(near(wet), wet, &Selection::cell));
    EXPECT_TRUE(grow(wet, Lod::Building).trees.empty());
    std::map<unsigned, Canopy> reference;
    unsigned trees = 0, dryTrees = 0, bridgeTests = 0;
    for (auto &[i, mesh] : banks) {
      SCOPED_TRACE(i);
      ASSERT_TRUE(std::ranges::contains(near(i), i, &Selection::cell));
      auto &plants = reference[i] = grow(i, Lod::Neighborhood);
      ASSERT_FALSE(plants.trees.empty());
      auto visual = geometry(city, {i, Lod::Neighborhood});
      EXPECT_EQ(visual.trees, plants.trees.size());
      EXPECT_FALSE(visual.mesh.indices.empty());
      EXPECT_TRUE(grow(i, Lod::District).trees.empty());
      EXPECT_NE(p.cells[i].rural, RuralUse::Woodland);
      trees += plants.trees.size();
      auto moisture = p.region.features.moisture;
      p.region.features.moisture = 0.;
      dryTrees += grow(i, Lod::Neighborhood).trees.size();
      p.region.features.moisture = moisture;
      for (auto &tree : plants.trees) {
        auto q = Point(tree.root);
        auto at = rendered(mesh, q);
        ASSERT_TRUE(at);
        EXPECT_LE(at->water, .1201);
        for (Point axis :
             {Point(1., 0.), Point(0., 1.), Point(-1., 0.), Point(0., -1.)}) {
          auto edge = rendered(mesh, q + tree.radius * axis);
          ASSERT_TRUE(edge);
          EXPECT_LT(edge->water, .5);
        }
        EXPECT_NEAR(tree.root.z, at->height, .01);
        EXPECT_LT(tree.height, 16.);
        auto s = planet::sample(p.world, p.up(q));
        EXPECT_LT(s.incision, .9625f);
        EXPECT_GT(s.vegetation, 0.f);
        EXPECT_LE(s.ice, .2f);
      }
      for (const auto &road : p.streets) {
        auto a = p.nodes[road.a].point, d = p.nodes[road.b].point - a;
        if (road.crossing == Crossing::Tunnel ||
            glm::distance(a, p.cells[i].center) >
                1.5 * p.pitch + glm::length(d))
          continue;
        bridgeTests += road.crossing == Crossing::RiverBridge;
        for (auto &tree : plants.trees) {
          auto q = Point(tree.root);
          double t = std::clamp(glm::dot(q - a, d) / glm::dot(d, d), 0., 1.);
          EXPECT_GT(glm::distance(q, a + d * t), tree.radius + .5 * road.width);
        }
      }
    }
    EXPECT_GT(bridgeTests, 0u);
    EXPECT_GT(trees, dryTrees);
    for (auto &[i, expected] : std::views::reverse(reference)) {
      auto close = grow(i, Lod::Building);
      ASSERT_EQ(close.trees.size(), expected.trees.size());
      for (size_t j = 0; j < close.trees.size(); ++j) {
        auto &a = close.trees[j], &b = expected.trees[j];
        EXPECT_EQ(a.id, b.id);
        EXPECT_EQ(a.root, b.root);
        EXPECT_EQ(a.radius, b.radius);
        EXPECT_EQ(a.height, b.height);
      }
      Mesh m;
      close.append(m);
      EXPECT_LE(m.vertices.size(), Canopy::limit);
      EXPECT_NO_THROW(m.finalize());
    }
    p.region.features.temperature = 245.;
    for (auto &[i, _] : banks)
      EXPECT_TRUE(grow(i, Lod::Building).trees.empty());
    EXPECT_EQ(woodland, p.continuity.woodland);
  }
}
} // namespace
} // namespace omg::city::metro
