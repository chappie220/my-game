#include "game/runtime/metro_yards.hpp"
#include "engine/settlement/metro/courtyard.hpp"
#include "engine/settlement/metro/stages.hpp"
#include "game/runtime/metro_streetscape.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <limits>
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
  void addStreetAndPark() {
    p.side = 1;
    auto &c = p.cells[0];
    c.blockCount = 2;
    c.corners = {Point{-20, -20}, {185, -20}, {185, 126}, {-20, 126}};
    c.heights.fill(20.);
    for (auto pt : {Point{-10, -7}, Point{170, -7}, Point{60, -7},
                    Point{171, 115}, Point{64, 110}})
      p.nodes.push_back({0, pt, 20.});
    auto &b = p.blocks.emplace_back();
    b.id = 92;
    b.nodes = {2, 1, 3, 4};
    b.halfWidth.fill(6.);
    b.space = Space::CommunityPark;
    auto &s = p.streets[0];
    s.id = 88;
    s.width = 12.;
    s.b = 1;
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

// A whole separating edge is required. Testing vertices alone would miss
// a narrow drive through the middle of the loading bay or arrival ribbon.
void expectReservedSpace(const Lot &plot, const Courtyard &yard) {
  const auto &b = plot.building;
  auto heading = glm::normalize(b.entrance - plot.access);
  auto side =
      Point{-heading.y, heading.x} * (b.use == Use::Factory ? 2.9 : 1.31);
  auto top = b.entrance + .08 * heading;
  Quad arrival{plot.access - side, top - side, top + side, plot.access + side};
  for (auto &part : {yard.approach, yard.boundary}) {
    auto separate = [&](const auto &obstacle) {
      for (unsigned j = 0; j < 4; ++j) {
        auto edge = glm::normalize(part[(j + 1) % 4] - part[j]);
        if (std::ranges::all_of(obstacle, [&](Point pt) {
              return glm::dot(Point{-edge.y, edge.x}, pt - part[j]) < -.01;
            }))
          return true;
      }
      return false;
    };
    EXPECT_TRUE(separate(b.footprint));
    EXPECT_TRUE(separate(arrival));
    if (!b.serviceBay.empty()) {
      EXPECT_TRUE(separate(b.serviceBay));
    }
  }
}

TEST_F(MetroYards, ShearedFreightYardRespectsBayDoorAndCrossSlope) {
  factory();
  auto &plot = lot();
  plot.boundary = {Point{0., 0.}, {34., 0.}, {-9., 108.}, {-43., 107.}};
  plot.access = {14., -6.};
  plot.building.entrance = {14., 11.};
  plot.building.footprint = {{8., 11.}, {20., 11.}, {20., 28.}, {8., 28.}};
  plot.building.serviceBay = {{6., 2.}, {22., 2.}, {22., 8.}, {6., 8.}};
  auto &cell = p.cells.front();
  cell.corners = {Point{-50., -10.}, {50., -10.}, {50., 120.}, {-50., 120.}};
  auto freight = courtyard(p, plot);
  ASSERT_TRUE(freight);
  EXPECT_EQ(freight->use, YardUse::Service);
  ASSERT_GT(freight->bays, 0u);
  expectReservedSpace(plot, *freight);
  auto &pad = freight->activity;
  EXPECT_NEAR(glm::distance(pad[1], pad[0]), 3.6 * freight->bays, 1.e-8);
  EXPECT_NEAR(glm::distance(pad[3], pad[0]), 8., 1.e-8);
  for (auto pt : pad)
    EXPECT_GT(clearance(freight->boundary, pt), 0.);
  auto across = glm::normalize(pad[1] - pad[0]);
  EXPECT_NEAR(glm::dot(freight->approach[1] - freight->approach[0], across),
              4.2, 1.e-8);

  p.streets.front().railReserve = true;
  auto walk = courtyard(p, plot);
  ASSERT_TRUE(walk);
  ASSERT_TRUE(walk->path);
  EXPECT_EQ(walk->bays, 0u);
  expectReservedSpace(plot, *walk);
  // The side walk is level, but the final cross path climbs at 10%.
  for (unsigned j = 0; j < 4; ++j)
    cell.heights[j] = 20. + .1 * glm::dot(cell.corners[j], across);
  EXPECT_FALSE(courtyard(p, plot));
  cell.heights.fill(20.);
  ASSERT_TRUE(courtyard(p, plot));
  plot.building.serviceBay = {{1., 2.}, {31., 2.}, {30.5, 6.}, {-1., 6.}};
  EXPECT_FALSE(courtyard(p, plot));
}

// Test the actual lot generator on both sides of a skewed village block.
// There is no single frontage-normal line from the houses to the rear.
TEST_F(MetroYards, SkewedVillageKeepsFrontageAndCapacityAcrossRegeneration) {
  auto &cell = p.cells.front();
  cell.pattern = Pattern::Village;
  cell.blockCount = 1;
  cell.corners = {Point{0., 0.}, {234., 0.}, {336., 230.}, {98., 232.}};
  cell.district = 0;
  p.districts.emplace_back().role = Function::Village;
  p.fabric[0].fringe = 1.;
  p.place.residents = 78;
  p.budget.target = .1;
  auto &b = p.blocks.front();
  b.use = Zone::Residential;
  b.nodes = {0, 1, 2, 3};
  b.frontage = {0, 1, 2, 3};
  b.halfWidth.fill(5.);
  b.area = 54000.;
  b.lots = {7, 7};
  p.streets.clear();
  for (unsigned j = 0; j < 4; ++j) {
    p.nodes.push_back({j, cell.corners[j], cell.heights[j]});
    p.streets.push_back(
        {j, j, (j + 1) % 4, 0, StreetClass::Local, Crossing::Surface, 10.});
  }
  std::set<Id> ids;
  for (Id seed : {4581, 74821}) {
    auto plan = p;
    plan.blocks.front().id = derive(seed, 953);
    balance(plan);
    auto before = plan.totals;
    auto first = generate(plan, 0);
    ASSERT_EQ(first.lots.size(), 14u);
    ASSERT_EQ(before.buildings, first.lots.size());
    ASSERT_GT(before.capacity.residents, 0u);
    std::vector<Courtyard> yards;
    unsigned gardens = 0;
    for (auto &plot : first.lots) {
      SCOPED_TRACE(plot.id);
      auto result = courtyard(plan, plot);
      ASSERT_TRUE(result);
      auto &yard = yards.emplace_back(*result);
      EXPECT_TRUE(ids.insert(yard.id).second);
      expectReservedSpace(plot, yard);
      gardens += yard.use == YardUse::KitchenGarden;
      auto &q = plot.boundary;
      auto x = glm::normalize(q[1] - q[0]);
      for (auto gate : {yard.approach[0], yard.approach[1]})
        EXPECT_NEAR(glm::dot(Point{-x.y, x.x}, gate - q[0]), 0., 1.e-8);
      for (auto point : yard.approach)
        EXPECT_GE(clearance(q, point), -1.e-8);
      for (auto point : yard.boundary)
        EXPECT_GT(clearance(q, point), 0.);
      for (auto point : yard.activity)
        EXPECT_GT(clearance(yard.boundary, point), 0.);
      ASSERT_TRUE(yard.path);
      auto &path = *yard.path;
      for (auto point : path)
        EXPECT_GE(clearance(yard.boundary, point), -1.e-8);
      for (unsigned k = 0; k < 2; ++k) {
        EXPECT_NEAR(clearance(yard.approach, path[k]), 0., 1.e-8);
        EXPECT_NEAR(clearance(yard.activity, path[k + 2]), 0., 1.e-8);
      }
    }
    EXPECT_GT(gardens, 0u);
    auto rebuilt = generate(plan, 0);
    ASSERT_EQ(rebuilt.lots.size(), first.lots.size());
    for (size_t k = rebuilt.lots.size(); k-- > 0;) {
      EXPECT_EQ(courtyard(plan, rebuilt.lots[k]), yards[k]);
      EXPECT_EQ(rebuilt.lots[k].building.footprint,
                first.lots[k].building.footprint);
    }
    EXPECT_EQ(plan.totals.buildings, before.buildings);
    EXPECT_EQ(plan.totals.capacity.residents, before.capacity.residents);
    EXPECT_EQ(plan.totals.capacity.jobs, before.capacity.jobs);
    EXPECT_EQ(plan.totals.publicSpace, before.publicSpace);
    EXPECT_EQ(plan.totals.floors, before.floors);
  }
}

TEST_F(MetroYards, GardenBedsLeaveAContinuousAisleAtBothDepths) {
  p.fabric[0].fringe = 1.;
  p.cells[0].soil = 1.;
  auto &plot = lot();
  plot.building.use = Use::House;
  plot.building.footprint = {{17., 11.}, {34., 11.}, {34., 30.}, {17., 30.}};
  plot.access.x = plot.building.entrance.x = 25.5;
  for (bool deep : {false, true}) {
    plot.boundary =
        deep ? Quad{Point{0., 0.}, {42., 0.}, {92., 116.}, {49., 115.}}
             : Quad{Point{0., 0.}, {42., 0.}, {42., 36.6}, {0., 36.6}};
    auto yard = courtyard(p, plot);
    ASSERT_TRUE(yard);
    ASSERT_EQ(yard->use, YardUse::KitchenGarden);
    ASSERT_TRUE(yard->path);
    auto &path = *yard->path;
    auto across = glm::normalize(path[3] - path[2]);
    auto entry = (path[3] + path[2]) * .5;
    Mesh medium, close;
    Canopy distant, near;
    yards(medium, p, page, {0, Lod::Neighborhood, entry}, distant);
    yards(close, p, page, {0, Lod::Building, entry}, near);
    ASSERT_GT(close.vertices.size(), medium.vertices.size());
    EXPECT_LE(close.vertices.size() + near.trees.size() * Canopy::cost.front(),
              380u);
    for (size_t i = 0; i < medium.vertices.size(); ++i) {
      EXPECT_EQ(close.vertices[i].position, medium.vertices[i].position);
      EXPECT_EQ(close.vertices[i].albedo, medium.vertices[i].albedo);
    }
    for (size_t i = medium.vertices.size(); i < close.vertices.size(); ++i) {
      Point point(close.vertices[i].position);
      EXPECT_GT(clearance(yard->activity, point), 0.);
      EXPECT_GE(std::abs(glm::dot(point - entry, across)), .7);
    }
  }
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
      if (yard.path) {
        EXPECT_LT(clearance(*yard.path, tree.center), -tree.radius);
      }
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
      Canopy canopy;
      yards(mesh, p, page, {0, lod, {20., 30.}}, canopy);
      // The original plot budget still covers all fixed details and tree
      // proxies. Extra branches and foliage use the shared street budget.
      EXPECT_LE(mesh.vertices.size() +
                    canopy.trees.size() * Canopy::cost.front(),
                lod == Lod::Building ? 380u : 32u);
      canopy.append(mesh);
      ASSERT_NO_THROW(mesh.finalize());
      if (lod == Lod::District) {
        EXPECT_EQ(mesh.vertices.size(), 4u);
        district = mesh;
      }
      EXPECT_LE(mesh.vertices.size(),
                lod == Lod::Building
                    ? 380u + Canopy::cost.back() * canopy.trees.size()
                    : 32u);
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
    Canopy canopy;
    yards(far, p, page, {0, Lod::Building, {500., 500.}}, canopy);
    canopy.append(far);
    EXPECT_LE(far.vertices.size(), 32u);
  }
  page.lots.clear();
  Mesh vacant;
  Canopy canopy;
  yards(vacant, p, page, {0, Lod::Building, {}}, canopy);
  canopy.append(vacant);
  EXPECT_TRUE(vacant.vertices.empty());
}
TEST_F(MetroYards, TreeRefinementKeepsPlannedRootsAndCrownEnvelopes) {
  auto yard = courtyard(p, lot());
  ASSERT_TRUE(yard);
  ASSERT_GT(yard->treeCount, 0u);
  auto collect = [&](Lod lod) {
    Mesh mesh;
    Canopy canopy;
    yards(mesh, p, page, {0, lod, yard->trees[0].center}, canopy);
    return canopy.trees;
  };
  auto close = collect(Lod::Building);
  auto distant = collect(Lod::Neighborhood);
  ASSERT_EQ(distant.size(), 1u);
  ASSERT_EQ(close.size(), yard->treeCount);
  EXPECT_EQ(distant[0].root, close[0].root);
  EXPECT_EQ(distant[0].leaves, close[0].leaves);
  EXPECT_EQ(distant[0].height, close[0].height);
  EXPECT_EQ(distant[0].radius, close[0].radius);
  for (size_t i = 0; i < close.size(); ++i) {
    auto tree = close[i];
    EXPECT_EQ(Point(tree.root), yard->trees[i].center);
    EXPECT_EQ(tree.radius, yard->trees[i].radius);
    EXPECT_NEAR(tree.root.z, ground(p.cells[0], Point(tree.root)) + .13, 1.e-7);
    std::array distances{0., 50., 96., 148.,
                         std::numeric_limits<double>::infinity()};
    size_t previous = Canopy::limit;
    Mesh closest;
    for (double distance : distances) {
      tree.distance = distance;
      Canopy canopy{{tree}};
      Mesh mesh;
      canopy.append(mesh);
      ASSERT_NO_THROW(mesh.finalize());
      const auto level = canopy.trees.front().detail;
      EXPECT_EQ(mesh.vertices.size(), Canopy::cost.at(level));
      EXPECT_LT(mesh.vertices.size(), previous);
      previous = mesh.vertices.size();
      double span = 0., top = 0.;
      for (auto &v : mesh.vertices) {
        auto d = glm::dvec3(v.position) - tree.root;
        span = std::max(span, glm::length(Point(d)));
        top = std::max(top, d.z);
      }
      EXPECT_GE(span, .63 * tree.radius);
      EXPECT_LE(span, tree.radius + 1.e-5);
      EXPECT_GE(top, .90 * tree.height);
      EXPECT_LE(top, tree.height + 1.e-5);
      if (level == 4)
        closest = std::move(mesh);
      if (level == 3) {
        // The closest tier only interleaves additional leaf pairs.
        size_t found = 0;
        for (auto &v : closest.vertices)
          if (found < mesh.vertices.size() &&
              v.position == mesh.vertices[found].position &&
              v.albedo == mesh.vertices[found].albedo)
            ++found;
        EXPECT_EQ(found, mesh.vertices.size());
      }
    }
    EXPECT_EQ(previous, Canopy::cost.front());
  }
}

TEST_F(MetroYards, SidewalkAndParkCanopiesRespectAccessAndLocalClimate) {
  addStreetAndPark();
  auto collect = [&] {
    Mesh mesh;
    Canopy canopy;
    std::array roads{0u};
    streetscape(mesh, p, page, roads, {70., 30.}, 260., canopy);
    return canopy.trees;
  };
  auto before = collect();
  p.region.features.temperature += .1;
  p.region.features.moisture += .01;
  auto after = collect();
  ASSERT_EQ(before.size(), after.size());
  auto park = p.outline(p.blocks[1]);
  unsigned alongRoad = 0, inPark = 0, widened = 0;
  for (size_t i = 0; i < before.size(); ++i) {
    auto &tree = before[i];
    EXPECT_EQ(after[i].id, tree.id);
    EXPECT_EQ(after[i].root, tree.root);
    EXPECT_GT(after[i].leaves.b, tree.leaves.b);
    EXPECT_LT(glm::length(after[i].leaves - tree.leaves), .001f);
    EXPECT_GE(after[i].radius, tree.radius);
    EXPECT_LT(after[i].radius - tree.radius, .01);
    widened += after[i].radius > tree.radius;
    auto root = Point(tree.root);
    if (std::abs(root.y + 7.) < 6.) {
      ++alongRoad;
      EXPECT_GE(std::abs(root.x - lot().access.x), 2.2);
      Canopy canopy{{tree}};
      Mesh mesh;
      canopy.append(mesh);
      for (auto &v : mesh.vertices) {
        // Road width 12 m, 1.74 m footway on each side.
        if (v.position.z < tree.root.z + 3.75) {
          EXPECT_GT(std::abs(v.position.y + 7.), 4.26);
        }
      }
    } else {
      ++inPark;
      EXPECT_GE(clearance(park, root), 6. + tree.radius - 1.e-6);
    }
  }
  EXPECT_GT(alongRoad, 0u);
  EXPECT_GT(inPark, 0u);
  EXPECT_GT(widened, 0u);
}

TEST_F(MetroYards, ASharedBudgetIsIndependentOfPlantingOrder) {
  addStreetAndPark();
  std::array roads{0u};
  Mesh mesh;
  Canopy plants;
  streetscape(mesh, p, page, roads, {70., 30.}, 260., plants);
  auto publicCount = plants.trees.size();
  ASSERT_GT(publicCount, 12u);
  yards(mesh, p, page, {0, Lod::Building, {70., 30.}}, plants);
  ASSERT_GT(plants.trees.size(), publicCount);
  auto privateRoot = plants.trees.back().root;
  auto fixed = mesh.vertices.size();
  auto copy = plants;
  auto replay = mesh;
  std::ranges::reverse(copy.trees);
  plants.append(mesh);
  copy.append(replay);
  ASSERT_NO_THROW(mesh.finalize());
  ASSERT_NO_THROW(replay.finalize());
  size_t required = fixed;
  for (auto &tree : plants.trees)
    required += Canopy::cost.at(tree.detail);
  EXPECT_EQ(mesh.vertices.size(), required);
  EXPECT_LE(mesh.vertices.size(), 136000u);
  EXPECT_GT(mesh.vertices.size(), Canopy::limit / 2);
  EXPECT_TRUE(std::ranges::any_of(plants.trees, [&](auto &tree) {
    return tree.root == privateRoot && tree.detail > 1;
  }));
  EXPECT_EQ(mesh.indices, replay.indices);
  EXPECT_TRUE(std::ranges::equal(
      mesh.vertices, replay.vertices, [](const Vertex &a, const Vertex &b) {
        return a.position == b.position && a.normal == b.normal &&
               a.albedo == b.albedo;
      }));
}
} // namespace
} // namespace omg::city::metro
