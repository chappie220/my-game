#include "engine/planet/coordinates.hpp"
#include "engine/settlement/global.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>

namespace omg::city {
namespace {
// Two rows of three test regions on the 74821 plain. Probe real terrain
// between their centers while controlling endpoint restrictions.
std::vector<RegionProfile> fixture() {
  planet::Definition world;
  auto frame = planet::Tangent::at(
      planet::unitDirection({.914309826442, .02, -.404521373072}) *
      world.radius);
  std::vector<RegionProfile> regions(6);
  for (unsigned i = 0; i < regions.size(); ++i) {
    auto &r = regions[i];
    r.id = 200 + i;
    r.up = planet::unitDirection(
        frame.planet({600. * (i % 3), 300. * (i / 3), 0.}));
    r.features.elevation = planet::sample(world, r.up).height;
    r.features.cover = Cover::Grass;
    r.adjacent = {i, i % 3 ? i - 1 : i, i % 3 < 2 ? i + 1 : i, (i + 3) % 6};
  }
  return regions;
}
constexpr std::array<Center, 2> anchors{{{1, 0, 2000000}, {2, 2, 1500000}}};

TEST(Corridors, ProtectedSlopeFloodAndCoastalDetoursOrIsolation) {
  for (unsigned i = 0; i < 6; ++i) {
    auto regions = fixture();
    auto &via = regions[1];
    switch (i) {
    case 0:
      via.features.protection = .9;
      break;
    case 1:
      via.features.slope = .25;
      break;
    case 2:
      via.features.flood = .81;
      break;
    case 3:
      via.features.cover = Cover::Ocean;
      break;
    case 4:
      via.features.elevation += 900.;
      break;
    case 5:
      via.excluded = "protected";
      break;
    }
    auto result = connectRegions({}, regions, anchors);
    ASSERT_EQ(result.components, 1u);
    ASSERT_EQ(result.corridors.size(), 4u);
    for (auto &e : result.corridors) {
      EXPECT_NE(e.a, 1u);
      EXPECT_NE(e.b, 1u);
    }
    regions[4].features.cover = Cover::Ice;
    result = connectRegions({}, regions, anchors);
    EXPECT_EQ(result.components, 2u);
    EXPECT_TRUE(result.corridors.empty());
  }
}

TEST(Corridors, CostedCrossingHierarchyAndSeamOwnership) {
  auto regions = fixture();
  auto normal = connectRegions({}, regions, anchors);
  ASSERT_EQ(normal.corridors.size(), 2u);
  regions[4].features.cover = Cover::Ice;
  regions[1].features.river = .8;
  auto crossing = connectRegions({}, regions, anchors);
  ASSERT_EQ(crossing.corridors.size(), 2u);
  for (unsigned i = 0; i < 2; ++i) {
    auto &e = crossing.corridors[i];
    EXPECT_TRUE(e.bridge);
    EXPECT_NEAR(e.meters, 600, .01);
    EXPECT_EQ(e.road, Road::Highway);
    EXPECT_GT(e.cost, normal.corridors[i].cost);
  }
  regions[1].features.slope = .15;
  EXPECT_EQ(connectRegions({}, regions, anchors).components, 2u);

  auto inputs = std::vector<Center>(anchors.begin(), anchors.end());
  inputs.push_back({3, 4, 3000});
  regions = fixture();
  auto first = connectRegions({}, regions, inputs);
  std::ranges::reverse(inputs);
  for (auto &r : regions)
    std::ranges::reverse(r.adjacent);
  auto second = connectRegions({}, regions, inputs);
  EXPECT_EQ(first.components, 1u);
  EXPECT_EQ(first.expanded, 6u);
  ASSERT_EQ(first.corridors.size(), second.corridors.size());
  std::set<Id> ids;
  std::set<Road> levels;
  for (unsigned i = 0; i < first.corridors.size(); ++i) {
    auto &e = first.corridors[i];
    auto &f = second.corridors[i];
    EXPECT_LT(e.a, e.b);
    EXPECT_TRUE(ids.insert(e.id).second);
    levels.insert(e.road);
    EXPECT_EQ(e.id, f.id);
    EXPECT_EQ(e.road, f.road);
    EXPECT_EQ(e.cost, f.cost);
  }
  EXPECT_TRUE(levels.contains(Road::Local));
  EXPECT_TRUE(levels.contains(Road::Highway));
}

TEST(Corridors, FaceSeamAndInteriorHazards) {
  std::array<RegionProfile, 2> regions{};
  auto inputs = anchors;
  inputs[1].region = 1;
  for (unsigned y : {11u, 12u}) {
    regions[0].tile = {0, 4, 15, y};
    regions[1].tile = planet::neighbor(regions[0].tile, planet::Right);
    ASSERT_NE(regions[0].tile.face, regions[1].tile.face);
    for (unsigned i = 0; i < 2; ++i) {
      auto &r = regions[i];
      r.id = 400 + i;
      r.up = planet::direction(r.tile);
      r.adjacent.fill(1 - i);
      auto s = planet::sample({}, r.up);
      ASSERT_LT(s.water, .5);
      ASSERT_LT(s.ice, .65);
      r.features.cover = Cover::Grass;
      r.features.elevation = s.height;
      r.features.slope = std::tan(std::acos(glm::dot(r.up, s.normal)));
      ASSERT_LT(r.features.slope, .11);
    }
    auto result = connectRegions({}, regions, inputs);
    // The next parallel pair also has dry, gentle endpoints, but fails its
    // interior survey.
    ASSERT_EQ(result.corridors.size(), y == 11 ? 1u : 0u);
    if (y == 11) {
      EXPECT_DOUBLE_EQ(
          result.corridors.front().meters,
          planet::arcDistance(regions[0].up, regions[1].up, 6371000.));
    }
  }
}

TEST(Corridors, BadGraphOrAnchorsRejected) {
  auto regions = fixture();
  EXPECT_EQ(connectRegions({}, regions, {}).components, 0u);
  auto invalid = anchors;
  invalid[1].region = 0;
  EXPECT_THROW(connectRegions({}, regions, invalid), std::invalid_argument);
  regions[0].features.flood = -1.;
  EXPECT_THROW(connectRegions({}, regions, anchors), std::invalid_argument);
  regions[0].features.flood = 0.;
  regions[0].adjacent[1] = 999;
  EXPECT_THROW(connectRegions({}, regions, anchors), std::invalid_argument);
  regions[0].adjacent[1] = 2;
  EXPECT_THROW(connectRegions({}, regions, anchors), std::invalid_argument);
}
} // namespace
} // namespace omg::city
