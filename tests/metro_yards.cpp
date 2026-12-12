#include "game/runtime/metro_yards.hpp"
#include "engine/settlement/metro/courtyard.hpp"
#include <gtest/gtest.h>
#include <set>

namespace omg::city::metro {
namespace {
struct MetroYards : testing::Test {
  Plan p;
  Page page;
  void SetUp() override {
    auto &c = p.cells.emplace_back();
    c.corners = {Point{-10, -10}, {90, -10}, {90, 90}, {-10, 90}};
    c.heights = {20., 21., 23., 22.};
    c.slope = .023;
    c.fabric = 0;
    c.pattern = Pattern::Urban;
    c.soil = .7;
    p.region.features.temperature = 294.;
    p.region.features.moisture = .6;
    p.fabric.emplace_back().architecture.shade = .6;
    p.blocks.emplace_back().density = .45;
    p.streets.emplace_back().kind = StreetClass::Local;
    auto &lot = page.lots.emplace_back();
    lot.boundary = {Point{0., 0.}, {42., 0.}, {50., 65.}, {6., 60.}};
    lot.access = {21., -7.};
    lot.id = lot.building.parcel = 10;
    lot.building.entrance = {21., 11.};
    lot.building.footprint = {{8., 11.}, {34., 11.}, {34., 30.}, {8., 30.}};
    lot.building.use = Use::Apartment;
  }
  Lot &lot() { return page.lots.front(); }
  void factory() {
    lot().building.use = Use::Factory;
    lot().building.serviceBay = {{8., 2.}, {24., 2.}, {24., 8.}, {8., 8.}};
    p.streets[0].freight = true;
  }
};

double clearance(const Quad &q, Point point) {
  double value = 1.e9;
  for (unsigned i = 0; i < 4; ++i) {
    auto d = glm::normalize(q[(i + 1) % 4] - q[i]);
    value = std::min(value, glm::dot(Point{-d.y, d.x}, point - q[i]));
  }
  return value;
}

TEST_F(MetroYards, GateReachesRearViaWiderSideWithFreightAndDoorClear) {
  factory();
  auto yard = courtyard(p, lot());
  ASSERT_TRUE(yard);
  EXPECT_EQ(yard->use, YardUse::Service);
  EXPECT_GT(yard->bays, 0u);
  EXPECT_EQ(yard->treeCount, 0u);
  EXPECT_FALSE(yard->path);
  auto &a = yard->approach;
  EXPECT_NEAR(a[0].y, 0., 1.e-9);
  EXPECT_NEAR(a[1].y, 0., 1.e-9);
  EXPECT_EQ(a[2], yard->boundary[1]);
  for (auto pt : a) {
    EXPECT_GE(clearance(lot().boundary, pt), -1.e-8);
    EXPECT_GT(pt.x, 34.);
  }
  for (auto pt : yard->boundary) {
    EXPECT_GT(pt.y, 30.);
    EXPECT_GT(clearance(lot().boundary, pt), 0.);
  }
  for (auto pt : yard->activity)
    EXPECT_GE(clearance(yard->boundary, pt), 0.);
  EXPECT_EQ(p.cells[0].totals.publicSpace, 0.);
  EXPECT_EQ(p.totals.publicSpace, 0.);
}

TEST_F(MetroYards, NoDriveFromArterialsOrReservedTracksAndNoInfeasibleYard) {
  factory();
  auto &s = p.streets[0];
  s.railReserve = true;
  ASSERT_TRUE(courtyard(p, lot()));
  EXPECT_EQ(courtyard(p, lot())->bays, 0u);
  s.railReserve = false;
  s.freight = false;
  s.kind = StreetClass::Primary;
  ASSERT_TRUE(courtyard(p, lot()));
  EXPECT_EQ(courtyard(p, lot())->bays, 0u);
  for (auto kind : {StreetClass::Ramp, StreetClass::MetropolitanExpressway,
                    StreetClass::UrbanExpressway}) {
    s.kind = kind;
    EXPECT_FALSE(courtyard(p, lot()));
  }
  s.kind = StreetClass::Local;
  s.crossing = Crossing::Viaduct;
  EXPECT_FALSE(courtyard(p, lot()));
  s.crossing = Crossing::Surface;
  p.cells[0].slope = .15;
  EXPECT_FALSE(courtyard(p, lot()));
  p.cells[0].slope = .02;
  p.cells[0].terrain = GroundType::Wetland;
  EXPECT_FALSE(courtyard(p, lot()));
  p.cells[0].terrain = GroundType::Land;
  p.blocks[0].space = Space::CentralPark;
  EXPECT_FALSE(courtyard(p, lot()));
  p.blocks[0].space = Space::None;
  auto saved = lot().boundary;
  lot().boundary[3] = {3., 34.};
  EXPECT_FALSE(courtyard(p, lot()));
  lot().boundary = saved;
  lot().building.serviceBay = {{1., 2.}, {41., 2.}, {41., 7.}, {1., 7.}};
  EXPECT_FALSE(courtyard(p, lot()));
}

TEST_F(MetroYards, ShallowSitesTurnIntoTheSideAndMeasureTheActualGrade) {
  lot().boundary = {Point{0., 0.}, {42., 0.}, {42., 39.}, {0., 39.}};
  auto &c = p.cells[0];
  for (bool left : {false, true}) {
    lot().building.footprint = {{8., 11.}, {34., 11.}, {34., 30.}, {8., 30.}};
    for (auto &pt : lot().building.footprint)
      pt.x += left ? 3. : -3.;
    auto yard = courtyard(p, lot());
    ASSERT_TRUE(yard);
    ASSERT_TRUE(yard->path);
    auto &path = *yard->path;
    EXPECT_NEAR(glm::distance(path[2], path[3]), 1.4, 1.e-8);
    EXPECT_NEAR(path[2].x, path[3].x, 1.e-8);
    EXPECT_NEAR(clearance(yard->approach, path[0]), 0., 1.e-8);
    EXPECT_NEAR(clearance(yard->approach, path[1]), 0., 1.e-8);
    EXPECT_EQ(path[2].x > path[1].x, left);
  }
  c.heights = {20., 20., 36., 36.};
  EXPECT_FALSE(courtyard(p, lot()));
}

TEST_F(MetroYards, RepeatableProgramsWithPrivateAccessAndCrownClearance) {
  std::set<Id> ids;
  std::set<YardUse> kinds;
  std::vector<Courtyard> yards;
  for (Id i = 1; i <= 300; ++i) {
    lot().id = lot().building.parcel = i;
    lot().building.use = Use(i % 6);
    auto result = courtyard(p, lot());
    ASSERT_TRUE(result);
    auto &yard = yards.emplace_back(*result);
    ASSERT_TRUE(ids.insert(yard.id).second);
    kinds.insert(yard.use);
    for (auto point : yard.activity)
      EXPECT_GT(clearance(yard.boundary, point), 0.);
    if (yard.path) {
      auto &path = *yard.path;
      EXPECT_NEAR(clearance(yard.approach, path[0]), 0., 1.e-8);
      EXPECT_NEAR(clearance(yard.approach, path[1]), 0., 1.e-8);
      auto along = glm::normalize(path[3] - path[0]);
      EXPECT_GT(glm::dot(Point{along.y, -along.x}, path[1] - path[0]), 1.);
      EXPECT_GE(clearance(yard.activity, (*yard.path)[2]), -1.e-8);
      EXPECT_GE(clearance(yard.activity, (*yard.path)[3]), -1.e-8);
    } else
      EXPECT_GT(yard.bays, 0u);
    for (unsigned k = 0; k < yard.treeCount; ++k) {
      auto tree = yard.trees[k];
      EXPECT_GT(clearance(yard.boundary, tree.center), tree.radius);
      EXPECT_LT(clearance(yard.activity, tree.center), -tree.radius);
      EXPECT_LT(clearance(yard.approach, tree.center), -tree.radius);
      if (yard.path)
        EXPECT_LT(clearance(*yard.path, tree.center), -tree.radius);
    }
  }
  EXPECT_EQ(kinds.size(), 6u);
  for (Id i = yards.size(); i > 0; --i) {
    lot().id = lot().building.parcel = i;
    lot().building.use = Use(i % 6);
    EXPECT_EQ(courtyard(p, lot()), yards[i - 1]);
  }
}

TEST_F(MetroYards, LocalClimateAndHistoricMixVaryContinuously) {
  auto base = courtyard(p, lot());
  ASSERT_TRUE(base);
  p.fabric[0].historic += .01;
  p.region.features.temperature += .1;
  p.region.features.moisture += .01;
  auto other = courtyard(p, lot());
  ASSERT_TRUE(other);
  EXPECT_EQ(other->id, base->id);
  EXPECT_EQ(other->boundary, base->boundary);
  EXPECT_GT(other->heritage, base->heritage);
  EXPECT_GT(other->greenness, base->greenness);
  EXPECT_GT(other->shade, base->shade);
  EXPECT_LT(other->heritage - base->heritage, .01);
  EXPECT_LT(other->greenness - base->greenness, .01);
  EXPECT_LT(other->shade - base->shade, .01);
}
TEST_F(MetroYards, DetailRefinesOneGroundedPatchWithinFixedBudgets) {
  std::array<Lod, 3> levels{Lod::District, Lod::Neighborhood, Lod::Building};
  for (Id i = 1; i <= 72; ++i) {
    lot().id = lot().building.parcel = i;
    lot().building.use = Use(i % 6);
    Mesh district;
    for (auto lod : levels) {
      Mesh mesh;
      yards(mesh, p, page, {0, lod, {20., 30.}});
      ASSERT_NO_THROW(mesh.finalize());
      if (lod == Lod::District) {
        EXPECT_EQ(mesh.vertices.size(), 4u);
        district = mesh;
      }
      EXPECT_LE(mesh.vertices.size(), lod == Lod::Building ? 380u : 32u);
      for (unsigned j = 0; j < 4; ++j) {
        EXPECT_EQ(mesh.vertices[j].position, district.vertices[j].position);
        EXPECT_EQ(mesh.vertices[j].albedo, district.vertices[j].albedo);
      }
      for (auto &v : mesh.vertices) {
        auto xy = Point(v.position);
        EXPECT_GE(clearance(lot().boundary, xy), -1.e-5);
        EXPECT_GT(v.position.z, ground(p.cells[0], xy));
        EXPECT_NEAR(glm::length(v.normal), 1., 1.e-5);
        EXPECT_NEAR(glm::dot(v.normal, glm::vec3(v.tangent)), 0., 1.e-5);
        EXPECT_FALSE(xy.x >= 8. && xy.x <= 34. && xy.y >= 11. && xy.y <= 30.);
      }
      for (unsigned j = 0; j < mesh.indices.size(); j += 3) {
        auto &a = mesh.vertices[mesh.indices[j]];
        auto &b = mesh.vertices[mesh.indices[j + 1]];
        auto &c = mesh.vertices[mesh.indices[j + 2]];
        auto n = glm::cross(b.position - a.position, c.position - a.position);
        EXPECT_GT(glm::dot(n, a.normal + b.normal + c.normal), 0.f);
      }
    }
    Mesh far;
    yards(far, p, page, {0, Lod::Building, {500., 500.}});
    EXPECT_LE(far.vertices.size(), 32u);
  }
  page.lots.clear();
  Mesh vacant;
  yards(vacant, p, page, {0, Lod::Building, {}});
  EXPECT_TRUE(vacant.vertices.empty());
}
} // namespace
} // namespace omg::city::metro
