#include "engine/settlement/model.hpp"
#include <algorithm>
#include <array>
#include <gtest/gtest.h>
#include <set>

namespace omg::city {
namespace {
Graph loop(Polygon points) {
  Graph g;
  unsigned n = points.size();
  for (unsigned i = 0; i < n; ++i)
    g.nodes.push_back({i + 1, points[i]});
  for (unsigned i = 0; i < n; ++i) {
    unsigned j = (i + 1) % n;
    g.edges.push_back(
        {i + 50, i, j, Road::Local, 8, .1, {points[i], points[j]}});
  }
  return g;
}
Ground plain(Point p) {
  Ground g;
  g.height = 20. + .015 * p.y;
  g.slope = .015;
  return g;
}
bool inside(const Polygon &p, Point q, double margin = 0) {
  for (size_t i = 0; i < p.size(); ++i) {
    auto d = glm::normalize(p[(i + 1) % p.size()] - p[i]);
    if (glm::dot(Point(-d.y, d.x), q - p[i]) < margin - 1e-6)
      return false;
  }
  return true;
}
TEST(CityLots, ConcavityFrontageAndRepeatability) {
  auto g = loop({{0, 0}, {90, 0}, {90, 48}, {44, 48}, {44, 84}, {0, 84}});
  auto blocks = polygonize({}, g);
  ASSERT_EQ(blocks.blocks.size(), 1u);
  EXPECT_DOUBLE_EQ(blocks.blocks[0].area, 5904);
  EXPECT_DOUBLE_EQ(blocks.blocks[0].perimeter, 348);
  auto lots = subdivide({}, g, blocks, plain);
  ASSERT_GE(lots.size(), 4u);
  std::set<Id> ids;
  for (auto &p : lots) {
    EXPECT_TRUE(ids.insert(p.id).second);
    EXPECT_EQ(p.block, blocks.blocks.front().id);
    EXPECT_GE(p.frontage, 11);
    EXPECT_TRUE(inside(p.boundary, p.access));
    auto &e = g.edges.at(p.edge);
    auto a = e.line.front(), u = glm::normalize(e.line.back() - a);
    EXPECT_NEAR(std::abs(glm::dot(p.access - a, Point(-u.y, u.x))), 4.6, 1e-6);
    for (auto q : p.boundary)
      EXPECT_FALSE(q.x > 44 && q.y > 48);
  }
  std::reverse(g.edges.begin(), g.edges.end());
  auto again = subdivide({}, g, polygonize({}, g), plain);
  ASSERT_EQ(lots.size(), again.size());
  for (size_t i = 0; i < lots.size(); ++i) {
    EXPECT_EQ(lots[i].id, again[i].id);
    EXPECT_EQ(lots[i].boundary, again[i].boundary);
  }
  auto b = construct({}, lots, plain);
  ASSERT_FALSE(b.empty());
  for (auto &house : b) {
    auto p = std::ranges::find(lots, house.parcel, &Parcel::id);
    ASSERT_NE(p, lots.end());
    for (auto q : house.footprint)
      EXPECT_TRUE(inside(p->boundary, q, p->setback));
    EXPECT_EQ(house.entrance,
              (house.footprint.front() + house.footprint[1]) * .5);
    EXPECT_LT(glm::distance(house.entrance, p->access), 6.);
    EXPECT_TRUE(ids.insert(house.id).second);
    EXPECT_EQ(construct({}, std::span(&*p, 1), plain).at(0).footprint,
              house.footprint);
  }
}
TEST(CityLots, RejectFragmentsAndUnsafeTerrain) {
  auto narrow = loop({{0, 0}, {100, 0}, {100, 6}, {0, 6}});
  auto result = polygonize({}, narrow);
  EXPECT_TRUE(result.blocks.empty());
  EXPECT_NE(std::ranges::find(result.rejected, "narrow", &Rejection::reason),
            result.rejected.end());
  auto g = loop({{0, 0}, {65, 0}, {65, 66}, {0, 66}});
  auto blocks = polygonize({}, g);
  auto wet = [](Point) {
    Ground x;
    x.flood = .8;
    return x;
  };
  EXPECT_TRUE(subdivide({}, g, blocks, wet).empty());
  auto lots = subdivide({}, g, blocks, plain);
  EXPECT_TRUE(construct({}, lots, wet).empty());
  for (auto &e : g.edges)
    e.road = Road::Highway;
  EXPECT_TRUE(polygonize({}, g).blocks.empty());
  g.edges.back().id = g.edges.front().id;
  EXPECT_THROW(polygonize({}, g), std::invalid_argument);
}
TEST(CityLots, StandaloneSubdivisionReservesTheSameCornersAsPavement) {
  auto g = loop({{0, 0}, {75, 0}, {75, 70}, {0, 70}});
  auto blocks = polygonize({}, g);
  auto reference = subdivide({}, g, blocks, plain);
  ASSERT_FALSE(reference.empty());
  EXPECT_TRUE(g.intersections.empty());
  pave(g, plain);
  for (int i = 0; i < 2; ++i) {
    auto lots = subdivide({}, g, blocks, plain);
    ASSERT_EQ(lots.size(), reference.size());
    for (size_t j = 0; j < lots.size(); ++j) {
      EXPECT_EQ(lots[j].boundary, reference[j].boundary);
      EXPECT_EQ(lots[j].buildable, reference[j].buildable);
    }
    g.intersections.pop_back();
  }
}
TEST(CityLots, FootpathCannotServeTowerOrLoadingBay) {
  auto g = loop({{0, 0}, {110, 0}, {110, 105}, {0, 105}});
  g.edges.front().road = Road::Path;
  g.edges.front().width = 3.;
  auto blocks = polygonize({}, g);
  ASSERT_EQ(blocks.blocks.size(), 1u);
  auto &block = blocks.blocks.front();
  block.form = Form::Tower;
  auto lots = subdivide({}, g, blocks, plain);
  auto buildings = construct({}, lots, plain);
  ASSERT_TRUE(std::ranges::any_of(
      buildings, [](auto &b) { return !b.serviceBay.empty(); }));
  for (auto &p : lots)
    EXPECT_NE(g.edges.at(p.edge).road, Road::Path);
  block.form = Form::Park;
  auto gardens = subdivide({}, g, blocks, plain);
  EXPECT_TRUE(std::ranges::any_of(
      gardens, [&](auto &p) { return g.edges.at(p.edge).road == Road::Path; }));
  EXPECT_TRUE(construct({}, gardens, plain).empty());
}
TEST(CityLots, BuildingUsesAndMesh) {
  auto g = loop({{0, 0}, {75, 0}, {75, 70}, {0, 70}});
  auto blocks = polygonize({}, g);
  auto parcels = subdivide({}, g, blocks, plain);
  ASSERT_FALSE(parcels.empty());
  std::set<Use> uses;
  std::set<Roof> roofs;
  for (auto zone : {Zone::Residential, Zone::Commercial, Zone::Mixed,
                    Zone::Industrial, Zone::Public}) {
    auto p = parcels.front();
    p.zone = zone;
    for (unsigned i = 1; i <= 4; ++i) {
      p.id = i;
      auto b = construct({}, std::span(&p, 1), plain);
      ASSERT_EQ(b.size(), 1u);
      auto &h = b.front();
      uses.insert(h.use);
      roofs.insert(h.roof);
      auto m = buildingMesh(h, true);
      EXPECT_GT(m.indices.size(), buildingMesh(h, false).indices.size());
      EXPECT_NEAR(m.bounds.maximum.z, h.base + h.height, 1.e-4);
      EXPECT_NEAR(m.bounds.minimum.z, h.base - h.foundation, 1.e-4);
      for (auto &v : m.vertices)
        EXPECT_NEAR(glm::length(v.normal), 1., 1.e-5);
    }
  }
  EXPECT_EQ(uses.size(), 6u);
  EXPECT_EQ(roofs.size(), 3u);
}
Parcel frontage(Id id, Form form, Point origin = {}, double width = 38,
                double depth = 38) {
  Parcel p{};
  p.id = id;
  p.block = 5;
  p.form = form;
  p.area = width * depth;
  p.intensity = .85;
  p.frontage = width;
  p.setback = form == Form::Tower ? 4.5 : 2.;
  p.access = origin + Point{width * .5, 0};
  auto box = [&](double margin) {
    return Polygon{origin + Point{margin, margin},
                   origin + Point{width - margin, margin},
                   origin + Point{width - margin, depth - margin},
                   origin + Point{margin, depth - margin}};
  };
  p.boundary = box(0);
  p.buildable = box(p.setback);
  return p;
}

TEST(CityLots, RepositionWhenGroundFailsAndKeepPublicLandOpen) {
  auto garden = frontage(3, Form::Park, {40, 0});
  auto p = frontage(1, Form::Housing);
  auto lots = std::array{p, garden};
  auto original = construct({}, lots, plain);
  ASSERT_EQ(original.size(), 1u);
  auto wetFront = [](Point point) {
    auto g = plain(point);
    // The direct entrance remains dry, but the west corner cannot be built.
    if (point.x < 14 && point.y < 8.2)
      g.water = 1;
    return g;
  };
  ASSERT_GT(wetFront(original.front().footprint[0]).water, .5);
  auto moved = construct({}, lots, wetFront);
  ASSERT_EQ(moved.size(), 1u);
  const auto &b = moved.front();
  EXPECT_EQ(b.parcel, p.id);
  EXPECT_GT(b.attempt, 0u);
  EXPECT_GT(b.apron, original.front().apron);
  EXPECT_DOUBLE_EQ(b.entrance.y, b.apron);
  for (auto q : b.footprint) {
    EXPECT_TRUE(inside(p.buildable, q));
    EXPECT_LT(wetFront(q).water, .5);
  }
  EXPECT_TRUE(
      construct({}, lots, [](Point) { return Ground{0, .23}; }).empty());
  auto river = [](Point point) {
    auto g = plain(point);
    g.river = point.y > 0. ? .5 : 0.;
    return g;
  };
  EXPECT_TRUE(construct({}, lots, river).empty());
}
TEST(CityLots, TowersLeaveSunlightAndResolveConflictsInCanonicalOrder) {
  auto first = frontage(1, Form::Tower, {}, 34, 34);
  auto second = frontage(2, Form::Tower, {0, 34}, 34, 34);
  auto other = frontage(3, Form::Housing, {60, 0});
  other.block++;
  auto lots = std::array{first, second, other};
  auto cluster = construct({}, lots, plain);
  ASSERT_EQ(cluster.size(), 3u);
  auto &a = cluster[0], &b = cluster[1];
  EXPECT_GE(a.floors, 12u);
  EXPECT_GT(b.attempt, 0u);
  EXPECT_GT(b.footprint[0].y - a.footprint[3].y, .3 * a.height);
  std::reverse(lots.begin(), lots.end());
  auto replay = construct({}, lots, plain);
  auto single = construct({}, std::span(lots).subspan(1), plain);
  ASSERT_EQ(replay.size(), 3u);
  ASSERT_EQ(single.size(), 2u);
  for (unsigned i = 0; i < 2; ++i) {
    EXPECT_EQ(cluster[i].id, replay[i].id);
    EXPECT_EQ(cluster[i].footprint, replay[i].footprint);
    EXPECT_EQ(cluster[i].footprint, single[i].footprint);
    EXPECT_EQ(cluster[i].attempt, single[i].attempt);
  }
  auto weak = construct({}, lots, [](Point p) {
    auto g = plain(p);
    g.groundwater = 1.;
    return g;
  });
  ASSERT_EQ(weak.size(), 3u);
  for (auto &h : weak)
    EXPECT_LE(h.floors, 2u);
}

TEST(CityLots, ShallowTowerSiteScalesDownAndCornerAccessIsRejected) {
  auto p = frontage(2, Form::Tower, {}, 34, 22);
  auto lots = std::span(&p, 1);
  auto result = construct({}, lots, plain);
  ASSERT_EQ(result.size(), 1u);
  EXPECT_EQ(result.front().floors, 6u);
  p.access = p.boundary[1];
  EXPECT_TRUE(construct({}, lots, plain).empty());
  p.access = p.boundary[0];
  EXPECT_TRUE(construct({}, lots, plain).empty());
}

TEST(CityLots, FormControlsDensityAppearanceAndEntrance) {
  for (auto form : {Form::OldTown, Form::Boulevard, Form::Civic, Form::Housing,
                    Form::Tower, Form::Waterfront, Form::Hillside}) {
    auto p = frontage(2, form);
    auto make = [&]() { return construct({}, std::span(&p, 1), plain).at(0); };
    auto dense = make();
    p.intensity = 0;
    auto sparse = make();
    if (form == Form::Tower || form == Form::Housing) {
      EXPECT_GT(dense.floors, sparse.floors);
    }
    if (form == Form::Boulevard) {
      EXPECT_EQ(dense.use, Use::Office);
      EXPECT_EQ(sparse.use, Use::Shop);
    }
    if (form == Form::Civic) {
      EXPECT_EQ(dense.use, Use::Civic);
    }
    if (form == Form::Hillside) {
      EXPECT_LE(dense.floors, 2u);
    }
    EXPECT_GE(dense.apron, p.setback);
    EXPECT_NEAR(dense.entrance.y, dense.apron, 1.e-6);
    EXPECT_GT(dense.entrance.x, 0);
    EXPECT_LT(dense.entrance.x, p.frontage);
    auto near = buildingMesh(dense, true);
    auto far = buildingMesh(dense, false);
    EXPECT_GT(near.indices.size(), far.indices.size());
    EXPECT_LT(near.indices.size(), 24000u);
    for (auto *mesh : {&near, &far}) {
      EXPECT_NEAR(mesh->bounds.maximum.z, dense.base + dense.height, 1.e-4);
      for (auto &v : mesh->vertices)
        EXPECT_NEAR(glm::length(v.normal), 1., 1.e-5);
    }
  }
}

TEST(CityLots, CohortVariesStructuralTerracesAndPreservesBothLods) {
  auto p = frontage(1, Form::Tower);
  auto b = construct({}, std::span(&p, 1), plain).at(0);
  // Fix the entire envelope. Only the inherited identity varies here.
  b.floors = 18;
  b.height = b.floors * 3.2 + 2.8;
  using Steps = std::set<int>;
  std::set<Steps> profiles;
  auto decks = [&](const Mesh &m) {
    Steps result;
    for (size_t i = 0; i < m.indices.size(); i += 3) {
      auto point = [&](unsigned k) {
        return m.vertices[m.indices[i + k]].position;
      };
      auto a = point(0), c = point(1), d = point(2);
      auto cross = glm::cross(c - a, d - a);
      // Count only broad upward-facing terraces below the roofline.
      if (cross.z < 12 || a.z != c.z || a.z != d.z ||
          a.z >= b.base + b.height - 3.)
        continue;
      for (auto v : {a, c, d})
        EXPECT_TRUE(inside(b.footprint, Point(v), -1.e-4));
      result.insert(int(std::round((a.z - b.base) / 3.2)));
    }
    return result;
  };
  for (Id id = 1; id <= 24; ++id) {
    b.id = id;
    auto near = buildingMesh(b, true);
    auto far = buildingMesh(b, false);
    EXPECT_NEAR(near.bounds.maximum.z, b.base + b.height, 1.e-4);
    EXPECT_NEAR(far.bounds.maximum.z, b.base + b.height, 1.e-4);
    auto silhouette = decks(near);
    EXPECT_FALSE(silhouette.empty());
    EXPECT_EQ(silhouette, decks(far));
    EXPECT_EQ(silhouette, decks(buildingMesh(b, false)));
    EXPECT_LT(near.indices.size(), 24000u);
    EXPECT_LT(far.indices.size(), 4500u);
    profiles.insert(silhouette);
  }
  EXPECT_GE(profiles.size(), 4u);
}

TEST(CityLots, ShopFrontsVaryAwningsWithoutMovingTheDoor) {
  auto p = frontage(1, Form::Boulevard, {}, 17, 26);
  auto b = construct({}, std::span(&p, 1), plain).at(0);
  ASSERT_EQ(b.use, Use::Shop);
  std::set<size_t> patterns;
  for (Id id = 1; id <= 16; ++id) {
    b.id = id;
    auto mesh = buildingMesh(b, true);
    std::set<int> canopy;
    double left = 1e9, right = -1e9;
    for (auto &v : mesh.vertices) {
      Point relative = Point(v.position) - b.entrance;
      if (relative.y < -.5 && v.position.z > b.base + 2.6)
        canopy.insert(int(std::round(relative.x * 100)));
      if (std::abs(relative.y - .15) < 1.e-4 && v.position.z < b.base + .01) {
        left = std::min(left, relative.x);
        right = std::max(right, relative.x);
      }
    }
    EXPECT_NEAR(left, -.71, 1.e-4);
    EXPECT_NEAR(right, .71, 1.e-4);
    EXPECT_FALSE(canopy.empty());
    patterns.insert(canopy.size());
  }
  EXPECT_GE(patterns.size(), 2u);
}
} // namespace
} // namespace omg::city
