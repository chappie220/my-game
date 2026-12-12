#include "engine/settlement/envelope.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>

namespace omg::city {
namespace {
std::vector<Building> lot(Architecture style, Zone zone = Zone::Residential,
                          Form form = Form::Standard, double width = 36.) {
  Polygon p{{0, 0}, {width, 0}, {width, 40}, {0, 40}};
  Parcel parcel{17,   42, p,    p,  40 * width, width, 2., 0, {width * .5, 0},
                zone, {}, form, .75};
  Layout plan;
  plan.kind = Kind::Urban;
  plan.architecture = style;
  return construct(plan, std::span(&parcel, 1), [](Point) { return Ground{}; });
}
TEST(Envelope, SteppedFloorsShareMeshOpeningsAndServiceIds) {
  Architecture style;
  style.balcony = 1;
  auto buildings = lot(style, Zone::Residential, Form::Tower);
  ASSERT_EQ(buildings.size(), 1u);
  const auto &b = buildings.front();
  Utilities services;
  auto &power = services.networks[2];
  power.kind = Utility::Power;
  power.nodes.push_back(
      {121, b.entrance, b.base, Facility::Consumer, b.id, 50., 40.});
  const auto env = envelope(b, services);
  ASSERT_TRUE(env.services[2]);
  EXPECT_EQ(env.services[2]->id, 121u);
  EXPECT_EQ(env.services[2]->served, 40.);
  EXPECT_FALSE(env.services[1]);
  EXPECT_EQ(env.structure, StructureType::ReinforcedConcrete);
  ASSERT_EQ(env.floors.size(), b.floors);
  ASSERT_GE(b.floors, 12u);
  EXPECT_EQ(env.floors.front().boundary, b.footprint);
  EXPECT_NE(env.floors.back().boundary, b.footprint);
  EXPECT_EQ(env.building, b.id);
  EXPECT_EQ(env.parcel, b.parcel);
  EXPECT_EQ(env.use, b.use);
  EXPECT_EQ(env.orientation, b.orientation);
  EXPECT_EQ(env.height, b.height);
  auto mesh = buildingMesh(b, true);
  auto replay = envelope(b, {});
  ASSERT_EQ(replay.windows.size(), env.windows.size());
  ASSERT_FALSE(env.windows.empty());
  std::set<Id> ids{b.id};
  for (auto &floor : env.floors) {
    EXPECT_TRUE(ids.insert(floor.id).second);
    EXPECT_LT(floor.base, floor.ceiling);
    EXPECT_NE(floor.inside, floor.boundary);
    EXPECT_TRUE(floor.courtyard.empty());
  }
  auto check = [&](const Opening &opening) {
    EXPECT_TRUE(ids.insert(opening.id).second);
    ASSERT_LT(opening.floor, b.floors);
    EXPECT_NEAR(glm::length(opening.outward), 1., 1.e-8);
    for (auto &corner : opening.corners) {
      EXPECT_GE(corner.z + 1.e-8, env.floors[opening.floor].base);
      EXPECT_LE(corner.z, env.floors[opening.floor].ceiling);
      ASSERT_TRUE(std::ranges::any_of(mesh.vertices, [&](auto &v) {
        return v.position == glm::vec3(corner);
      }));
    }
  };
  check(env.entrance);
  EXPECT_EQ(env.entrance.floor, 0u);
  EXPECT_EQ(env.entrance.wall, 0u);
  for (size_t i = 0; i < env.windows.size(); ++i) {
    check(env.windows[i]);
    EXPECT_EQ(env.windows[i].id, replay.windows[i].id);
    EXPECT_EQ(env.windows[i].corners, replay.windows[i].corners);
  }
}
TEST(Envelope, ProxyUsesTheRealUpperStoreyOpeningsAndGlass) {
  for (auto use : {Use::Apartment, Use::Office}) {
    Architecture style;
    style.insulation = .9;
    style.shade = .85;
    auto buildings = lot(style, Zone::Residential, Form::Tower);
    ASSERT_EQ(buildings.size(), 1u);
    auto &b = buildings.front();
    b.use = use;
    auto env = envelope(b, {});
    ASSERT_GT(env.floors.size(), 3u);
    Mesh reduced;
    appendBuildingProxy(reduced, b, false);
    auto mesh = buildingMesh(b, true);
    auto glass = std::ranges::find_if(mesh.vertices, [](const Vertex &v) {
      return v.metalRough.x < 0.f && v.metalRough.y < 0.f;
    });
    ASSERT_NE(glass, mesh.vertices.end());
    auto shade = int(std::round(-glass->metalRough.y)) - 1;
    EXPECT_EQ(shade >= 4, use == Use::Office);
    unsigned checked = 0;
    double storey = env.floors[1].base - env.floors[0].base;
    for (unsigned i = 0; i < reduced.vertices.size(); ++i) {
      auto &start = reduced.vertices[i];
      if (start.metalRough.y >= 0.f)
        continue;
      // The lower corners of a setback start the next, narrower tier.
      auto &v = reduced.vertices.at(i + 2);
      i += 3;
      ASSERT_EQ(v.metalRough, start.metalRough);
      ASSERT_GT(v.uv.x, 0.f);
      ASSERT_GT(v.uv.y, start.uv.y);

      auto code = glm::vec2(256.f * v.metalRough.x, -v.metalRough.y);
      EXPECT_EQ((int(code.y) - 1) & 7, shade);
      for (unsigned level = unsigned(std::round(std::max(1.f, start.uv.y)));
           level < unsigned(std::round(v.uv.y)); ++level) {
        ASSERT_LT(level, env.floors.size());
        unsigned count = 0;
        for (auto &w : env.windows) {
          if (w.floor != level ||
              glm::dot(glm::dvec3(v.normal), w.outward) < .999)
            continue;
          auto z = env.floors[level].base;
          EXPECT_NEAR(w.corners[0].z, z + glm::fract(code.x) * storey, .001);
          EXPECT_NEAR(w.corners[2].z, z + glm::fract(code.y) * storey, .001);
          ++count;
        }
        if (use == Use::Apartment) {
          EXPECT_EQ(count, unsigned(std::round(v.uv.x)));
          EXPECT_NEAR(std::floor(code.x) / 255., v.normal.y > .5 ? .38 : .57,
                      .002);
        } else {
          EXPECT_EQ(count, 1u);
          EXPECT_GT(std::floor(code.x) / 255., .75);
        }
        ++checked;
      }
    }
    EXPECT_EQ(checked, 4 * (b.floors - 1));
  }
}
TEST(Envelope, WarmCoastAndColdUplandChangeGeometry) {
  Architecture warm;
  warm.shade = warm.coastal = warm.pitched = 1.;
  Architecture cold;
  cold.insulation = cold.pitched = 1.;
  warm.height = cold.height = {0., 1., 0.};
  auto a = lot(warm), b = lot(cold);
  ASSERT_EQ(a.size(), 1u);
  ASSERT_EQ(b.size(), 1u);
  auto coast = envelope(a.front(), {}), upland = envelope(b.front(), {});
  EXPECT_EQ(coast.building, upland.building);
  EXPECT_GT(a.front().apron, b.front().apron);
  EXPECT_LT(coast.height, upland.height);
  EXPECT_LT(coast.wallThickness, upland.wallThickness);
  EXPECT_EQ(coast.cladding, Cladding::WeatherproofPanel);
  EXPECT_EQ(upland.cladding, Cladding::InsulatedPanel);
  EXPECT_GT(coast.windows.size(), upland.windows.size());
}
TEST(Envelope, CourtyardHasNoRoofAcrossOpening) {
  Architecture style;
  style.height = {0., 1., 0.};
  style.courtyard = 1.;
  auto buildings = lot(style);
  ASSERT_EQ(buildings.size(), 1u);
  auto &b = buildings.front();
  auto env = envelope(b, {});
  auto center = (b.footprint[0] + b.footprint[2]) * .5;
  for (auto &floor : env.floors)
    ASSERT_EQ(floor.courtyard.size(), 4u);
  for (bool near : {false, true}) {
    auto mesh = buildingMesh(b, near);
    for (size_t i = 0; i < mesh.indices.size(); i += 3) {
      auto v = [&](size_t j) {
        return mesh.vertices[mesh.indices[i + j]].position;
      };
      if (v(0).z <= b.base + .01)
        continue;
      auto axis = [&](size_t j) { return Point(v(j)) - center; };
      auto cross = [&](size_t j) {
        auto a = axis(j), c = axis((j + 1) % 3);
        return a.x * c.y - a.y * c.x;
      };
      EXPECT_FALSE(cross(0) >= 0 && cross(1) >= 0 && cross(2) >= 0);
    }
  }
}
TEST(Envelope, FreightRequiresLoadingSpace) {
  auto buildings = lot({}, Zone::Industrial);
  ASSERT_EQ(buildings.size(), 1u);
  auto &b = buildings.front();
  ASSERT_EQ(b.serviceBay.size(), 4u);
  EXPECT_GE(b.apron, 3.75);
  EXPECT_GE(glm::distance(b.serviceBay[0], b.serviceBay[1]), 7.);
  EXPECT_GE(glm::distance(b.serviceBay[2], b.serviceBay[1]), 3.);
  EXPECT_EQ(envelope(b, {}).structure, StructureType::Steel);
  EXPECT_TRUE(lot({}, Zone::Industrial, Form::Standard, 14.).empty());
}
} // namespace
} // namespace omg::city
