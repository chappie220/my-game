#include "engine/settlement/envelope.hpp"
#include "engine/settlement/metro/detail.hpp"
#include "engine/settlement/metro/farming.hpp"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <numbers>
#include <set>
#include <vector>

namespace omg::city::metro {
namespace {
constexpr double km2 = 1.e6;

// L'Huilier's spherical excess, using the other diagonal from the planner.
// Rotation of this tangent chart onto the actual planet preserves arc lengths.
double measure(const Quad &q, double radius) {
  auto arc = [&](unsigned i, unsigned j) {
    auto point = [&](unsigned k) {
      return glm::normalize(glm::dvec3(q[k], radius));
    };
    return 2. * std::asin(.5 * glm::distance(point(i), point(j)));
  };
  auto triangle = [](double a, double b, double c) {
    double s = (a + b + c) * .5;
    return 4. * std::atan(std::sqrt(std::tan(.5 * s) * std::tan(.5 * (s - a)) *
                                    std::tan(.5 * (s - b)) *
                                    std::tan(.5 * (s - c))));
  };
  return radius * radius *
         (triangle(arc(0, 1), arc(3, 0), arc(1, 3)) +
          triangle(arc(1, 2), arc(2, 3), arc(1, 3)));
}

using Graph = std::vector<std::vector<unsigned>>;
void join(Graph &g, unsigned a, unsigned b) {
  g.at(a).push_back(b);
  g.at(b).push_back(a);
}
std::vector<unsigned> flood(const Graph &g, unsigned source,
                            std::vector<bool> &seen) {
  std::vector<unsigned> queue{source};
  seen.at(source) = true;
  for (size_t j = 0; j < queue.size(); ++j)
    for (auto i : g[queue[j]])
      if (!seen.at(i)) {
        seen[i] = true;
        queue.push_back(i);
      }
  return queue;
}
std::vector<bool> reached(const Graph &g, unsigned source) {
  std::vector<bool> seen(g.size());
  flood(g, source, seen);
  return seen;
}

void transport(const Plan &p) {
  std::vector<planet::Tile> address;
  for (auto &v : p.nodes)
    address.push_back(planet::locate(p.up(v.point), 12));
  unsigned seams = 0;
  std::set<StreetClass> hierarchy;
  Graph all(p.nodes.size()), spine(all.size()), freight(all.size()),
      rail(all.size()), bus(all.size());
  for (auto &s : p.streets) {
    auto &a = p.nodes.at(s.a), &b = p.nodes.at(s.b);
    auto length = glm::distance(a.point, b.point);
    ASSERT_GT(length, 0.) << s.id;
    double grade = s.kind <= StreetClass::UrbanExpressway ? .07
                   : s.kind == StreetClass::Ramp          ? .10
                                                          : .12;
    ASSERT_LE(std::abs(a.elevation - b.elevation), length * grade + .001)
        << s.id;
    ASSERT_GT(s.width, 0.);
    seams += address[s.a] != address[s.b];
    hierarchy.insert(s.kind);
    join(all, s.a, s.b);
    if (s.kind <= StreetClass::Secondary)
      join(spine, s.a, s.b);
    if (s.freight)
      join(freight, s.a, s.b);
    if (s.railReserve)
      join(rail, s.a, s.b);
    if (s.transit)
      join(bus, s.a, s.b);
  }
  EXPECT_GT(seams, 0u);
  EXPECT_EQ(seams, p.continuity.crossTileEdges);
  for (auto kind :
       {StreetClass::Primary, StreetClass::Secondary, StreetClass::Collector,
        StreetClass::Local, StreetClass::Residential})
    EXPECT_TRUE(hierarchy.contains(kind)) << name(kind);
  if (p.scale == Scale::Metropolis) {
    EXPECT_TRUE(hierarchy.contains(StreetClass::MetropolitanExpressway));
    EXPECT_TRUE(hierarchy.contains(StreetClass::UrbanExpressway));
    EXPECT_TRUE(hierarchy.contains(StreetClass::Ramp));
    EXPECT_GT(p.continuity.ramps, 1u);
  }
  auto root = p.cells.at(p.core).node;
  EXPECT_EQ(std::ranges::count(reached(all, root), false), 0);
  auto major = reached(spine, root), cargo = reached(freight, root),
       reservations = reached(rail, root), transit = reached(bus, root);
  for (auto &center : p.centers) {
    auto node = p.cells.at(center.cell).node;
    EXPECT_TRUE(major.at(node)) << name(center.role);
    if (center.role == Function::Industry || center.role == Function::Logistics) {
      EXPECT_TRUE(cargo.at(node)) << center.id;
    }
    if (center.role == Function::Transit ||
        center.role == Function::Commercial) {
      EXPECT_TRUE(reservations.at(node)) << center.id;
      EXPECT_TRUE(transit.at(node)) << center.id;
    }
  }
}

// Flood from the core using only shared surface frontages, then add real
// bridge crossings. Long access roads to villages cannot fill open land.
void fabric(const Plan &p) {
  Graph touching(p.cells.size());
  std::vector<unsigned> owner(p.streets.size(), none);
  double jurisdiction = 0., development = 0., built = 0., open = 0., farm = 0.,
         largestCell = 0., arable = 0., gardens = 0., woods = 0.;
  const auto &land = p.budget.rural;
  bool measured = land.basis != RuralBasis::Model;
  double paddy = 0., tea = 0.;
  double innerArea = 0., outerArea = 0., innerFloors = 0., outerFloors = 0.;
  double radius = std::sqrt(p.budget.target * km2 / std::numbers::pi);
  std::set<Zone> uses;
  std::set<Space> spaces;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    ASSERT_GE(c.canopy, 0.f);
    ASSERT_LE(c.canopy, 1.f);
    if (c.canopy > 0.f) {
      ASSERT_TRUE(c.pattern == Pattern::Natural ||
                  c.pattern == Pattern::Outside);
      ASSERT_TRUE(c.terrain == GroundType::Land ||
                  c.terrain == GroundType::Mountain);
      ASSERT_FALSE(c.frozenSoil);
    }
    if (c.pattern == Pattern::Outside) {
      ASSERT_EQ(c.rural, RuralUse::None);
      continue;
    }
    double area = measure(c.corners, p.world.radius);
    ASSERT_NEAR(area, c.area, .001) << c.id;
    jurisdiction += area;
    if (c.development)
      development += area;
    largestCell = std::max(largestCell, area);
    if (c.pattern == Pattern::Farmland) {
      ASSERT_FALSE(c.development);
      ASSERT_EQ(c.terrain, GroundType::Land);
      ASSERT_NE(c.node, none);
      ASSERT_NE(c.farmParent, none);
      farm += area;
      if (measured) {
        ASSERT_TRUE(c.rural == RuralUse::Cropland ||
                    c.rural == RuralUse::Garden);
        (c.rural == RuralUse::Garden ? gardens : arable) += area;
        ASSERT_LE(c.preferredPairs, 4u);
        unsigned pairs = 0;
        for (auto &strip : farmLayout(p, c)) {
          ASSERT_GT(strip.suitability, 0.);
          ASSERT_EQ(strip.crop == Crop::Fruit || strip.crop == Crop::Tea,
                    c.rural == RuralUse::Garden);
          if (strip.crop == Crop::Rice || strip.crop == Crop::Tea) {
            ++pairs;
            (strip.crop == Crop::Tea ? tea : paddy) += area / 8.;
          }
        }
        ASSERT_EQ(2u * c.preferredPairs, pairs);
      }
    } else if (c.rural == RuralUse::Woodland) {
      ASSERT_EQ(c.pattern, Pattern::Natural);
      ASSERT_GT(c.canopy, 0.f);
      woods += area;
    } else
      ASSERT_EQ(c.rural, RuralUse::None);
    if (!c.built()) {
      ASSERT_EQ(c.blockCount, 0u);
      continue;
    }
    ASSERT_TRUE(c.development);
    ASSERT_EQ(c.terrain, GroundType::Land);
    double gross = 0., footprint = 0.;
    Id buildings = 0;
    for (auto &b : p.blocksOf(i)) {
      ASSERT_EQ(b.cell, i);
      ASSERT_TRUE(b.buildings || b.space != Space::None);
      double size = measure(p.outline(b), p.world.radius);
      ASSERT_NEAR(size, b.area, .001) << b.id;
      gross += size;
      footprint += b.coverage * size;
      buildings += b.buildings;
      if (b.space == Space::None)
        uses.insert(b.use);
      else {
        ASSERT_EQ(b.buildings, 0u);
        spaces.insert(b.space);
        open += size;
      }
      for (unsigned side = 0; side < 4; ++side)
        for (auto id : {b.frontage[side], b.otherFrontage[side]}) {
          if (id == none)
            continue;
          auto &previous = owner.at(id);
          if (previous != none && previous != i && c.urban() &&
              p.cells.at(previous).urban())
            join(touching, previous, i);
          previous = i;
        }
    }
    ASSERT_NEAR(area, gross, .01) << c.id;
    ASSERT_NEAR(footprint, c.totals.footprint, .01);
    ASSERT_EQ(buildings, c.totals.buildings);
    built += gross;
    if (!c.urban())
      continue;
    auto distance = glm::distance(c.center, p.cells[p.core].center);
    if (distance < radius * .25) {
      innerArea += area;
      innerFloors += c.totals.floors;
    }
    if (distance > radius * .82) {
      outerArea += area;
      outerFloors += c.totals.floors;
    }
  }
  auto &v = p.continuity;
  EXPECT_EQ(v.incompleteFrontages, 0u);
  EXPECT_DOUBLE_EQ(v.adjacentShare, 1.);
  EXPECT_NEAR(jurisdiction, v.jurisdiction, 1.);
  EXPECT_NEAR(development, v.development, 1.);
  EXPECT_NEAR(built, v.built, 1.);
  EXPECT_NEAR(farm, v.farmland, 1.);
  EXPECT_LE(v.farmland, p.farmBudget);
  EXPECT_NEAR(arable, v.cropland, 1.);
  EXPECT_NEAR(gardens, v.garden, 1.);
  EXPECT_NEAR(woods, v.woodland, 1.);
  EXPECT_GT(woods, 0.);
  EXPECT_LE(built + farm + woods, jurisdiction);
  if (measured) {
    EXPECT_NEAR(farm, arable + gardens, 1.);
    EXPECT_NEAR(arable, land.cropland * km2, .5 * largestCell);
    EXPECT_NEAR(gardens, land.garden * km2, .5 * largestCell);
    EXPECT_NEAR(paddy, arable * land.paddyShare, .125 * largestCell);
    EXPECT_NEAR(tea, gardens * land.teaShare, .125 * largestCell);
    if (land.woodland > 0.) {
      EXPECT_NEAR(woods, land.woodland * km2, .5 * largestCell);
    }
  }
  EXPECT_EQ(v.unreachableFields, 0u);
  EXPECT_EQ(v.farmHaul.contacts, std::ranges::count(p.cells, Pattern::Farmland,
                                                    &Neighborhood::pattern));
  EXPECT_NEAR(open, v.publicSpace, 1.);
  EXPECT_NEAR(open, p.totals.publicSpace, 1.);
  EXPECT_GE(built, p.budget.target * km2 - 1.);
  EXPECT_LE(built, p.budget.target * km2 + largestCell);
  EXPECT_LT(built, development);
  EXPECT_LT(development, jurisdiction);
  EXPECT_GT(open / built, .04);
  EXPECT_LT(open / built, .35);
  ASSERT_GT(innerArea, 0.);
  ASSERT_GT(outerArea, 0.);
  EXPECT_GT(innerFloors / innerArea, outerFloors / outerArea);
  EXPECT_GT(v.coreDensity, v.fringeDensity);
  for (auto use : {Zone::Residential, Zone::Commercial, Zone::Industrial,
                   Zone::Public, Zone::Mixed})
    EXPECT_TRUE(uses.contains(use));
  for (auto kind : {Space::CentralPark, Space::DistrictPark,
                    Space::CommunityPark, Space::NeighborhoodGreen,
                    Space::GreenCorridor, Space::Plaza, Space::Sports})
    EXPECT_TRUE(spaces.contains(kind)) << name(kind);
  std::vector<bool> dry(p.cells.size());
  unsigned components = 0;
  double largest = 0.;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    if (dry[i] || !p.cells[i].urban())
      continue;
    double island = 0.;
    for (auto j : flood(touching, i, dry))
      island += p.cells[j].area;
    largest = std::max(largest, island);
    ++components;
  }
  EXPECT_EQ(components, v.dryComponents);
  EXPECT_NEAR(largest, v.largestDry, 1.);
  unsigned decks = 0;
  for (auto &road : p.streets)
    if (road.crossing == Crossing::RiverBridge) {
      unsigned a = p.nodes.at(road.a).cell, b = p.nodes.at(road.b).cell;
      if (a == b)
        continue;
      ++decks;
      if (p.cells.at(a).urban() && p.cells.at(b).urban())
        join(touching, a, b);
    }
  EXPECT_EQ(decks, v.bridges);
  auto across = reached(touching, p.core);
  double connected = 0.;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (!c.urban())
      continue;
    ASSERT_TRUE(across[i]) << c.id;
    connected += c.area;
  }
  EXPECT_NEAR(connected, v.main, 1.);
  EXPECT_GT(connected, .9 * built);
  EXPECT_EQ(v.mainComponents, 1u);
  EXPECT_EQ(v.roadComponents, 1u);
  EXPECT_EQ(v.disconnectedBlocks, 0u);
  EXPECT_EQ(v.unreachableCenters, 0u);
}

void districts(const Plan &p) {
  std::vector<Id> ids;
  auto collect = [&](auto &objects) {
    for (auto &object : objects)
      ids.push_back(object.id);
  };
  collect(p.cells);
  collect(p.districts);
  collect(p.centers);
  collect(p.blocks);
  collect(p.streets);
  collect(p.nodes);
  std::ranges::sort(ids);
  ASSERT_EQ(std::adjacent_find(ids.begin(), ids.end()), ids.end());
  std::vector<unsigned> memberships(p.cells.size());
  std::set<Function> functions;
  Capacity assigned{}, capacity{};
  unsigned employers = 0;
  auto key = [](Point a, Point b) { return std::array{a.x, a.y, b.x, b.y}; };
  for (unsigned k = 0; k < p.districts.size(); ++k) {
    auto &d = p.districts[k];
    SCOPED_TRACE(d.id);
    auto &center = p.centers.at(d.center);
    ASSERT_EQ(center.district, k);
    EXPECT_EQ(d.role, center.role);
    functions.insert(d.role);
    EXPECT_GT(d.streets, 0u);
    EXPECT_EQ(p.cells.at(center.cell).district, k);
    std::set<std::array<double, 4>> boundary;
    Totals total{};
    double area = 0.;
    for (auto i : d.cells) {
      auto &c = p.cells.at(i);
      ASSERT_EQ(c.district, k);
      ++memberships[i];
      area += c.area;
      total += c.totals;
      ASSERT_LE(c.totals.assigned.residents, c.totals.capacity.residents);
      for (unsigned j = 0; j < unsigned(Sector::Count); ++j)
        ASSERT_LE(c.totals.assigned.jobs[j], c.totals.capacity.jobs[j]);
      for (unsigned j = 0; j < 4; ++j) {
        auto n = p.neighbor(i, j);
        if (n == none || p.cells[n].district != k)
          boundary.insert(key(c.corners[j], c.corners[(j + 1) % 4]));
      }
    }
    for (auto [a, b] : d.boundary)
      ASSERT_EQ(boundary.erase(key(a, b)), 1u);
    EXPECT_TRUE(boundary.empty());
    EXPECT_NEAR(area, d.area, .01);
    EXPECT_EQ(total.assigned.jobs, d.totals.assigned.jobs);
    EXPECT_EQ(total.capacity.jobs, d.totals.capacity.jobs);
    EXPECT_EQ(total.assigned.residents, d.totals.assigned.residents);
    EXPECT_EQ(total.capacity.residents, d.totals.capacity.residents);
    EXPECT_EQ(total.services, d.totals.services);
    assigned += total.assigned;
    capacity += total.capacity;
    employers += center.secondary && total.assigned.employment() > 0;
    if (d.role == Function::Waterfront) {
      EXPECT_TRUE(p.cells[center.cell].waterfront);
    }
    if (d.role == Function::Village && p.pitch >= 320.) {
      auto &c = p.cells.at(center.cell);
      std::set<Zone> junction;
      unsigned plazas = 0;
      for (auto &b : p.blocksOf(center.cell)) {
        if (!std::ranges::contains(b.nodes, c.node))
          continue;
        if (b.space == Space::Plaza)
          ++plazas;
        else if (b.space == Space::None)
          junction.insert(b.use);
      }
      EXPECT_EQ(plazas, 1u);
      EXPECT_TRUE(junction.contains(Zone::Commercial));
      EXPECT_TRUE(junction.contains(Zone::Agricultural));
      EXPECT_TRUE(junction.contains(Zone::Public));
      EXPECT_EQ(c.blockCount, 16u);
      EXPECT_GT(c.totals.services, 0u);
      EXPECT_GT(c.totals.assigned.residents, 0u);
      if (!c.waterfront) {
        EXPECT_LT(c.totals.publicSpace, .2 * c.area);
      }
    }
    if (d.role == Function::Industry) {
      EXPECT_GT(total.assigned.jobs[unsigned(Sector::Industrial)], 0u);
    }
    if (d.role == Function::Logistics) {
      EXPECT_GT(total.assigned.jobs[unsigned(Sector::Transport)], 0u);
    }
    if (d.role == Function::Core || d.role == Function::Commercial) {
      EXPECT_GT(total.assigned.jobs[unsigned(Sector::Commercial)], 0u);
    }
    if (d.role == Function::HighDensity || d.role == Function::MediumDensity ||
        d.role == Function::LowDensity) {
      EXPECT_GT(total.assigned.residents, 0u);
    }
  }
  for (unsigned i = 0; i < p.cells.size(); ++i)
    ASSERT_EQ(memberships[i], unsigned(p.cells[i].built())) << i;
  for (auto &reserve : p.reserves) {
    auto center = Point(p.frame.local(reserve.up * p.world.radius));
    EXPECT_FALSE(p.cells.at(p.nearest(center)).built()) << reserve.id;
  }
  EXPECT_EQ(assigned.residents, p.place.residents);
  EXPECT_EQ(assigned.employment(), p.place.jobs);
  EXPECT_EQ(assigned.residents, p.totals.assigned.residents);
  EXPECT_EQ(assigned.jobs, p.totals.assigned.jobs);
  EXPECT_EQ(capacity.jobs, p.totals.capacity.jobs);
  EXPECT_EQ(capacity.residents, p.totals.capacity.residents);
  for (auto count : assigned.jobs)
    EXPECT_GT(count, 0u);
  EXPECT_GT(employers, 1u);
  EXPECT_GT(p.totals.services, 0u);
  for (auto role :
       {Function::Core, Function::Historic, Function::HighDensity,
        Function::MediumDensity, Function::LowDensity, Function::Commercial,
        Function::Industry, Function::Logistics, Function::Education,
        Function::Health, Function::Government, Function::Ecology,
        Function::Transit, Function::Satellite, Function::Village,
        Function::Agriculture})
    EXPECT_TRUE(functions.contains(role)) << name(role);
}

void verify(const Plan &p) {
  ASSERT_FALSE(p.centers.empty());
  ASSERT_EQ(p.centers.front().cell, p.core);
  ASSERT_TRUE(p.cells.at(p.core).urban());
  ASSERT_NO_FATAL_FAILURE(transport(p));
  ASSERT_NO_FATAL_FAILURE(fabric(p));
  ASSERT_NO_FATAL_FAILURE(districts(p));
}

void banks(const Plan &p) {
  ASSERT_TRUE(
      std::ranges::contains(p.centers, Function::Waterfront, &Center::role));
  EXPECT_TRUE(
      std::ranges::contains(p.blocks, Space::WaterfrontPark, &Block::space));
}
void river(const Plan &p) {
  ASSERT_GT(p.continuity.bridges, 0u);
  EXPECT_GT(p.continuity.dryComponents, 1u);
  EXPECT_LT(p.continuity.largestDry, p.continuity.main);
  for (auto &link : p.links)
    if (link.crossing == Crossing::RiverBridge) {
      ASSERT_FALSE(link.deck.empty());
      EXPECT_TRUE(std::ranges::any_of(link.deck, [&](auto q) {
        return planet::sample(p.world, p.up(Point(q))).incision > .925;
      }));
    }
}

// Reconstruct the occupied floor plates through the full envelope path.
// The court polygon includes its enclosing wall, which counts towards GFA.
double measuredFloorArea(const Building &b) {
  auto shape = envelope(b, {});
  EXPECT_EQ(shape.floors.size(), b.floors);
  double total = 0.;
  auto area = [](const Polygon &q, double inset) {
    return (glm::distance(q[0], q[1]) - inset) *
           (glm::distance(q[1], q[2]) - inset);
  };
  for (auto &floor : shape.floors) {
    total += area(floor.boundary, 0.);
    if (!floor.courtyard.empty())
      total -= area(floor.courtyard, 2. * shape.wallThickness);
  }
  return total;
}

// Exercise actual subdivision in neighborhoods spanning two planetary tiles.
// Parcels remain owned once even if a building crosses the tile edge.
void seamParcels(const Plan &p) {
  std::vector<Id> ids;
  unsigned split = 0;
  auto tile = [&](Point pt) { return planet::locate(p.up(pt), 12); };
  for (auto &district : p.districts) {
    for (auto i : district.cells) {
      auto &c = p.cells[i];
      auto first = tile(c.corners.front());
      if (std::ranges::all_of(c.corners,
                              [&](Point pt) { return tile(pt) == first; }))
        continue;
      auto page = generate(p, i);
      ASSERT_EQ(page.lots.size(), c.totals.buildings);
      double covered = 0., floorArea = 0.;
      for (auto &lot : page.lots) {
        auto &building = lot.building;
        ids.push_back(lot.id);
        ids.push_back(building.id);
        ASSERT_EQ(p.blocks.at(lot.block).cell, i);
        ASSERT_EQ(lot.id, building.parcel);
        ASSERT_EQ(building.footprint.size(), 4u);
        auto &f = building.footprint;
        split += std::ranges::any_of(
            f, [&](Point pt) { return tile(pt) != tile(f[0]); });
        auto area = glm::distance(f[0], f[1]) * glm::distance(f[1], f[2]);
        covered += area;
        floorArea += measuredFloorArea(building);
        auto &road = p.streets.at(lot.street);
        auto a = p.nodes.at(road.a).point, b = p.nodes.at(road.b).point;
        ASSERT_NEAR(glm::distance(a, lot.access) + glm::distance(lot.access, b),
                    glm::distance(a, b), 1.e-6)
            << lot.id;
      }
      ASSERT_NEAR(covered, c.totals.footprint, .01);
      ASSERT_NEAR(floorArea, c.totals.floors, .01);
      break;
    }
  }
  EXPECT_GT(split, 0u);
  std::ranges::sort(ids);
  EXPECT_EQ(std::adjacent_find(ids.begin(), ids.end()), ids.end());
}

// Sample the generated parcels on both sides, independently of the folded
// block heights. A density-only interpolation would miss a stepped skyline.
void streetWalls(const Plan &p) {
  std::vector<double> heights(p.cells.size()), jumps;
  auto height = [&](unsigned i) {
    auto &value = heights[i];
    if (!value) {
      auto page = generate(p, i);
      EXPECT_EQ(page.lots.size(), p.cells[i].totals.buildings);
      for (auto &lot : page.lots)
        value += lot.building.height;
      value /= double(page.lots.size());
    }
    return value;
  };
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &a = p.cells[i];
    if (!a.urban() || !a.totals.buildings)
      continue;
    for (unsigned edge = 0; edge < 4; ++edge) {
      auto j = p.neighbor(i, edge);
      if (j == none || j <= i)
        continue;
      auto &b = p.cells[j];
      if (b.urban() && b.totals.buildings && b.district != a.district)
        jumps.push_back(std::abs(height(i) - height(j)));
    }
  }
  auto &stats = p.continuity.districtHeight;
  ASSERT_EQ(stats.contacts, jumps.size());
  ASSERT_FALSE(jumps.empty());
  std::ranges::sort(jumps);
  EXPECT_NEAR(jumps[std::ceil(.95 * jumps.size()) - 1], stats.p95, 1.e-8);
  EXPECT_NEAR(jumps.back(), stats.maximum, 1.e-8);
  EXPECT_LT(stats.mean, 7.5);
  EXPECT_LT(stats.p95, 19.);
  EXPECT_LT(p.continuity.districtFar.mean, .5);
}

// Secondary job markets have recognizable clusters of their own. Preserve
// lower centers too, and keep the dominant concentration at the main hub.
void skyline(const Plan &p) {
  double main = 0., second = 0.;
  unsigned clusters = 0, lower = 0;
  for (auto &center : p.centers) {
    if (center.cell != p.core &&
        (!center.secondary || center.role != Function::Commercial))
      continue;
    auto &d = p.districts.at(center.district);
    auto at = p.cells.at(center.cell).center;
    double peak = 0.;
    unsigned offices = 0;
    for (auto i : d.cells) {
      if (glm::distance(p.cells.at(i).center, at) > 1200.)
        continue;
      for (auto &lot : generate(p, i).lots) {
        auto &b = lot.building;
        peak = std::max(peak, b.height);
        offices += b.use == Use::Office && b.height >= 85.;
      }
    }
    if (center.cell == p.core) {
      main = peak;
      EXPECT_GT(offices, 60u);
    } else {
      second = std::max(second, peak);
      clusters += offices >= 3;
      lower += peak < 100.;
    }
  }
  EXPECT_GT(main, 180.);
  EXPECT_LT(second, .88 * main);
  EXPECT_GE(clusters, 3u);
  EXPECT_GT(lower, 0u);
}

TEST(MetroPlanning, Guangzhou) {
  auto p = plan(study("guangzhou"));
  EXPECT_EQ(p.policy.identity, Identity::Guangzhou);
  EXPECT_EQ(p.place.residents, 19101000u);
  EXPECT_EQ(p.scale, Scale::Metropolis);
  EXPECT_NEAR(p.continuity.jurisdiction / km2, 7434.4, .3);
  EXPECT_NEAR(p.continuity.development / km2, 2135., .3);
  EXPECT_NEAR(p.continuity.built / km2, 1431.83, .3);
  EXPECT_GE(p.continuity.main / km2, 1300.);
  EXPECT_EQ(p.budget.rural.basis, RuralBasis::Survey);
  EXPECT_EQ(p.budget.rural.year, 2025u);
  EXPECT_NEAR(p.continuity.cropland / km2, 78.0294879 * 20. / 3., .14);
  EXPECT_NEAR(p.continuity.garden / km2, 150.2438049 * 20. / 3., .14);
  EXPECT_NEAR(p.continuity.woodland / km2, 389.19832035 * 20. / 3., .14);
  verify(p);
  seamParcels(p);
  streetWalls(p);
  skyline(p);
  auto &g = p.continuity.districtDensity;
  EXPECT_GT(g.contacts, 1000u);
  EXPECT_LT(g.mean, .05);
  EXPECT_LT(g.p95, .12);
  EXPECT_LT(g.maximum, .21);
  // Compare built form as well as density. A uniform field can still hide
  // a sudden step in office heights at an administrative line.
  auto &c = p.continuity;
  EXPECT_EQ(c.withinDensity.contacts + g.contacts, c.adjacentDensity.contacts);
  EXPECT_GT(c.coreHeight.contacts, 20u);
  EXPECT_LT(c.coreHeight.mean, 6.);
  EXPECT_LT(c.coreHeight.p95, 15.);
  EXPECT_LT(c.districtHeight.p95, 9.);
  EXPECT_LT(c.districtFar.mean, .34);
  EXPECT_EQ(c.districtHeight.contacts, c.districtFar.contacts);
  banks(p);
  river(p);
}
TEST(MetroPlanning, RejectsInconsistentRuralReferencesBeforeSurveying) {
  auto world = planSettlements();
  auto id = world.places.at(0).id;
  for (auto reference : {
           RuralReference{.cropland = 1.},
           RuralReference{.teaShare = .5},
           RuralReference{.basis = RuralBasis::Survey},
           RuralReference{.year = 2025},
           RuralReference{RuralBasis::Survey, 2025, -1.},
           RuralReference{RuralBasis::Survey, 2025, 0., NAN},
           RuralReference{RuralBasis::Survey, 2025, 1., 1., INFINITY},
           RuralReference{RuralBasis::Survey, 2025, 1., 1., 0., 1.2},
           RuralReference{RuralBasis(-1), 2025},
       })
    EXPECT_THROW(plan(world, id, {.rural = reference}), std::invalid_argument);
}
TEST(MetroPlanning, CompactUrbanMarketHonorsTheMeasuredHousingDemand) {
  auto world = planSettlements();
  for (auto [region, population] :
       {std::pair{1311u, 56378u}, {1116u, 56974u}, {910u, 52753u}}) {
    SCOPED_TRACE(region);
    auto center =
        std::ranges::find(world.centers, region, &city::Center::region);
    ASSERT_NE(center, world.centers.end());
    auto p = plan(world, center->id);
    ASSERT_EQ(p.place.type, SettlementType::SmallCity);
    ASSERT_LT(p.budget.target, 5.);
    EXPECT_EQ(p.place.residents, population);
    EXPECT_EQ(p.totals.assigned.residents, p.place.residents);
    EXPECT_EQ(p.totals.assigned.employment(), p.place.jobs);
    EXPECT_GE(p.totals.capacity.residents, p.place.residents);
    EXPECT_LE(p.budget.target, world.land.at(p.place.region).urban * 1.e-6);
    Id homes = 0;
    for (auto &d : p.districts)
      for (auto i : d.cells)
        for (auto &lot : generate(p, i).lots) {
          auto &b = lot.building;
          if (b.use != Use::Apartment && b.use != Use::House)
            continue;
          homes += Id(measuredFloorArea(b) * (b.floors < 5 ? .82 : .67) / 32.);
        }
    EXPECT_EQ(homes, p.totals.capacity.residents);
    EXPECT_GT(p.districts[0].totals.floors / p.districts[0].area,
              p.totals.floors / p.continuity.built);
  }
}
TEST(MetroPlanning, HighlandTerracesRespectMarketsAndExplicitAreaLimits) {
  auto world = planSettlements();
  unsigned cold = 0;
  for (auto region : {140u, 1203u, 332u, 185u, 985u, 13u, 581u}) {
    SCOPED_TRACE(region);
    auto center =
        std::ranges::find(world.centers, region, &city::Center::region);
    ASSERT_NE(center, world.centers.end());
    auto p = plan(world, center->id);
    EXPECT_LT(p.budget.target, p.initialTarget);
    EXPECT_GE(p.continuity.built, p.budget.target * km2 - 1.);
    EXPECT_LE(p.continuity.built, p.budget.development * km2 + 1.);
    EXPECT_EQ(p.continuity.roadComponents, 1u);
    EXPECT_EQ(p.continuity.mainComponents, 1u);
    EXPECT_EQ(p.totals.assigned.residents, p.place.residents);
    EXPECT_EQ(p.totals.assigned.employment(), p.place.jobs);
    for (auto &c : p.cells) {
      if (c.frozenSoil) {
        EXPECT_NE(c.pattern, Pattern::Farmland);
      }
      if (!c.built())
        continue;
      cold += c.frozenSoil;
      ASSERT_EQ(c.terrain, GroundType::Land);
      for (auto corner : c.corners)
        ASSERT_LE(planet::sample(p.world, p.up(corner)).ice,
                  maximumSettlementIce);
    }
    if (region == 140u) {
      auto limit = p.budget;
      limit.target = p.initialTarget;
      limit.development = limit.target * 1.2;
      EXPECT_THROW(plan(world, center->id, limit), std::runtime_error);
    }
  }
  EXPECT_GT(cold, 0u);
}
TEST(MetroPlanning, ConnectedTerracesAndInfillRespectActualHousingEnvelopes) {
  struct Sample {
    Id seed;
    std::vector<unsigned> regions;
  };
  for (const auto &sample :
       {Sample{99278, {474, 1322, 88}}, Sample{2026, {373, 178}},
        Sample{2024, {1453}}, Sample{42, {1418}}}) {
    SCOPED_TRACE(sample.seed);
    GlobalConfig config;
    config.world.seed = sample.seed;
    auto world = planSettlements(config);
    for (auto region : sample.regions) {
      SCOPED_TRACE(region);
      auto center =
          std::ranges::find(world.centers, region, &city::Center::region);
      ASSERT_NE(center, world.centers.end());
      auto p = plan(world, center->id);
      EXPECT_EQ(p.continuity.roadComponents, 1u);
      EXPECT_EQ(p.continuity.mainComponents, 1u);
      EXPECT_EQ(p.continuity.unreachableCenters, 0u);
      EXPECT_EQ(p.continuity.disconnectedBlocks, 0u);
      EXPECT_GE(p.continuity.built, p.budget.target * km2 - 1.);
      EXPECT_LE(p.continuity.built, p.budget.development * km2 + 1.);
      EXPECT_EQ(p.totals.assigned.residents, p.place.residents);
      EXPECT_EQ(p.totals.assigned.employment(), p.place.jobs);
      EXPECT_GT(p.totals.publicSpace, 0.);
      if (p.place.type < SettlementType::Town) {
        EXPECT_DOUBLE_EQ(p.initialTarget, p.budget.target);
        EXPECT_LE(p.budget.target, world.land.at(region).urban * 1.e-6);
      } else {
        EXPECT_LT(p.budget.target, p.initialTarget);
      }
      if (sample.seed == 42) {
        auto limit = p.budget;
        limit.jurisdiction = 400.;
        EXPECT_THROW(plan(world, center->id, limit), std::runtime_error);
      }
      Id homes = 0;
      for (auto &d : p.districts)
        for (auto i : d.cells) {
          ASSERT_EQ(p.cells.at(i).terrain, GroundType::Land);
          for (auto &lot : generate(p, i).lots) {
            auto &b = lot.building;
            if (b.use == Use::Apartment || b.use == Use::House)
              homes +=
                  Id(measuredFloorArea(b) * (b.floors < 5 ? .82 : .67) / 32.);
          }
        }
      EXPECT_EQ(homes, p.totals.capacity.residents);
      EXPECT_GE(homes, p.place.residents);
    }
  }
}
TEST(MetroPlanning, RuralPlansProtectNeighboringSettlementsInBothDirections) {
  auto world = planSettlements();
  for (auto id : {7266004322987756697ULL, 10351492832682396564ULL}) {
    SCOPED_TRACE(id);
    auto p = plan(world, id);
    ASSERT_EQ(p.place.region, 279u);
    EXPECT_EQ(p.totals.assigned.residents, p.place.residents);
    EXPECT_FALSE(p.reserves.empty());
    for (auto &site : world.places) {
      if (site.region != p.place.region || site.id == id)
        continue;
      ASSERT_TRUE(std::ranges::contains(p.reserves, site.id, &Place::id));
      auto center = Point(p.frame.local(site.up * p.world.radius));
      for (auto &cell : p.cells)
        if (cell.built() || cell.pattern == Pattern::Farmland) {
          EXPECT_GE(glm::distance(center, cell.center),
                    site.radius + p.pitch * .84);
        }
    }
  }
}
TEST(MetroPlanning, Delta) {
  auto p = plan(study("river"));
  verify(p);
  river(p);
}
TEST(MetroPlanning, Coastal) {
  auto p = plan(study("coast"));
  verify(p);
  banks(p);
  EXPECT_TRUE(std::ranges::contains(p.cells, GroundType::Ocean,
                                    &Neighborhood::terrain));
  EXPECT_GE(p.continuity.built / km2, 200.);
}
TEST(MetroPlanning, Mountain) {
  auto p = plan(study("mountain"));
  verify(p);
  double relief = 0.;
  for (auto &c : p.cells)
    if (c.terrain == GroundType::Mountain)
      relief += c.area;
  EXPECT_GT(relief, .05 * p.continuity.jurisdiction);
}
TEST(MetroPlanning, Satellites) {
  auto p = plan(study("satellites"));
  verify(p);
  EXPECT_GT(std::ranges::count(p.centers, Function::Satellite, &Center::role),
            1);
  for (auto &center : p.centers)
    if (center.role == Function::Satellite) {
      auto &d = p.districts.at(center.district);
      EXPECT_GT(d.totals.assigned.residents, 0u);
      EXPECT_GT(d.totals.assigned.employment(), 0u);
      EXPECT_GT(d.cells.size(), 1u);
      EXPECT_GT(
          glm::distance(p.cells[center.cell].center, p.cells[p.core].center),
          std::sqrt(p.continuity.main / std::numbers::pi));
    }
}
TEST(MetroPlanning, Farmland) {
  auto p = plan(study("farms"));
  verify(p);
  EXPECT_GT(p.continuity.farmland, .1 * p.continuity.jurisdiction);
  EXPECT_LE(p.continuity.farmland, p.farmBudget);
  auto it =
      std::ranges::find(p.cells, Pattern::Farmland, &Neighborhood::pattern);
  ASSERT_NE(it, p.cells.end());
  auto page = generate(p, unsigned(it - p.cells.begin()));
  EXPECT_TRUE(page.lots.empty());
  ASSERT_FALSE(page.fields.empty());
  double area = 0.;
  for (auto &field : page.fields) {
    EXPECT_GT(field.suitability, 0.);
    EXPECT_EQ(field.farm, it->id);
    area += field.area;
  }
  EXPECT_GT(area, 0.);
  EXPECT_LT(area, it->area);
}
TEST(MetroPlanning, WorkingFieldsAgreeWithTheSurveyAndAllotment) {
  auto p = plan(study("farms"));
  ASSERT_GT(p.continuity.farmTrackLength, 0.);
  ASSERT_LT(p.continuity.farmTrackLength, p.continuity.roadLength);
  ASSERT_GT(p.continuity.farmHaul.p95, 0.);
  std::set<Id> ids;
  std::set<unsigned> hubs;
  std::array<CropArea, unsigned(Crop::Count)> measured{};
  double net = 0.;
  for (unsigned i = unsigned(p.cells.size()); i--;) {
    auto &c = p.cells[i];
    if (c.pattern != Pattern::Farmland) {
      ASSERT_EQ(c.farmService, none);
      continue;
    }
    ASSERT_LT(c.farmService, p.cells.size());
    auto &hub = p.cells[c.farmService];
    ASSERT_TRUE(hub.pattern == Pattern::Village ||
                hub.pattern == Pattern::Farm);
    ASSERT_NE(hub.node, none);
    hubs.insert(c.farmService);
    auto far = farmLayout(p, c);
    auto near = generate(p, i);
    ASSERT_EQ(near.fields.size(), far.size());
    double s = 0.;
    for (unsigned k = 0; k < far.size(); ++k) {
      auto &a = near.fields[k];
      auto &b = far[k];
      ASSERT_EQ(a.id, b.id);
      ASSERT_TRUE(ids.insert(a.id).second);
      ASSERT_EQ(a.crop, b.crop);
      ASSERT_EQ(a.practice, b.practice);
      ASSERT_TRUE(std::ranges::equal(a.boundary, b.boundary));
      ASSERT_GT(a.suitability, 0.);
      ASSERT_LE(a.suitability, p.agriculture.scores[unsigned(a.crop)]);
      ASSERT_LT(c.slope, needs(a.crop).slope);
      ASSERT_LT(c.elevation, needs(a.crop).elevation);
      ASSERT_NEAR(a.area, measure(b.boundary, p.world.radius), .001);
      double demand =
          std::max(0., needs(a.crop).water - p.agriculture.rainfall) * a.area;
      ASSERT_NEAR(a.irrigation, demand, 1.e-5);
      auto &record = measured[unsigned(a.crop)];
      ++record.plots;
      record.area += a.area;
      record.irrigation += demand;
      s += a.area;
    }
    ASSERT_GT(s, 0.);
    ASSERT_LT(s, c.area);
    net += s;
  }
  unsigned varieties = 0;
  for (unsigned i = 0; i < measured.size(); ++i) {
    auto &expected = measured[i];
    auto &actual = p.crops[i];
    EXPECT_EQ(actual.plots, expected.plots);
    EXPECT_NEAR(actual.area, expected.area, .001);
    EXPECT_NEAR(actual.irrigation, expected.irrigation, .01);
    varieties += expected.plots != 0;
  }
  EXPECT_GE(varieties, 3u);
  EXPECT_GE(hubs.size(), 2u);
  EXPECT_LT(net, p.continuity.farmland);
  EXPECT_EQ(Id(net / 42000.),
            p.totals.capacity.jobs[unsigned(Sector::Agriculture)]);
  EXPECT_THROW(farmLayout(p, p.cells[p.core]), std::invalid_argument);
  // An intact urban component cannot conceal a missing field approach.
  ASSERT_FALSE(p.farmLegs.empty());
  auto &first = p.farmLegs.front();
  first.streets[2] = first.streets.front();
  auto missed = analyze(p);
  EXPECT_EQ(missed.roadComponents, 1u);
  EXPECT_GT(missed.unreachableFields, 0u);
  EXPECT_EQ(missed.unreachableFields + missed.farmHaul.contacts,
            p.continuity.farmHaul.contacts);
}

TEST(MetroPlanning, AgriculturalHoldingsShareOneRegionalAllocation) {
  GlobalConfig config;
  config.level = 2;
  config.population = 750000;
  auto world = planSettlements(config);
  std::map<unsigned, double> used;
  unsigned rural = 0;
  for (auto &place : world.places) {
    double area = farmAllocation(world, place);
    ASSERT_GE(area, 0.);
    used[place.region] += area;
    rural += (place.parent != 0);
  }
  EXPECT_GT(rural, 0u);
  for (auto [region, area] : used)
    EXPECT_NEAR(area, world.land[region].farmland, .01);
}
TEST(MetroPlanning, HamletMarketsAndFarmShedsHaveActualStreetFrontages) {
  GlobalConfig config;
  config.world.seed = 74833;
  auto world = planSettlements(config);
  for (auto place : {7020064786035925693ULL, 15055191351954595947ULL}) {
    auto p = plan(world, place);
    EXPECT_EQ(p.place.type, SettlementType::Hamlet);
    EXPECT_EQ(p.totals.assigned.residents, p.place.residents);
    EXPECT_EQ(p.totals.assigned.employment(), p.place.jobs);
    EXPECT_GT(p.totals.assigned.jobs[unsigned(Sector::Commercial)], 0u);
    unsigned shops = 0;
    for (auto &lot : generate(p, p.core).lots)
      if (lot.building.use == Use::Shop) {
        ++shops;
        EXPECT_LT(lot.street, p.streets.size());
        EXPECT_LE(lot.building.floors, 2u);
      }
    EXPECT_GT(shops, 0u);
  }
  auto p = plan(planSettlements(), 15546591274471817484ULL);
  EXPECT_EQ(p.place.type, SettlementType::Farmstead);
  unsigned houses = 0, stores = 0;
  for (auto &lot : generate(p, p.core).lots) {
    auto &b = lot.building;
    EXPECT_LT(lot.street, p.streets.size());
    EXPECT_EQ(p.blocks[lot.block].use, Zone::Agricultural);
    if (b.use == Use::House)
      ++houses;
    if (b.use == Use::Factory) {
      ++stores;
      EXPECT_EQ(b.floors, 1u);
      EXPECT_EQ(b.roof, Roof::Gable);
      EXPECT_FALSE(b.serviceBay.empty());
    }
  }
  EXPECT_EQ(houses, p.place.homes);
  EXPECT_EQ(stores, houses);
  EXPECT_EQ(houses + stores, p.totals.buildings);
  EXPECT_EQ(p.totals.assigned.residents, p.place.residents);
  EXPECT_EQ(p.totals.assigned.employment(), p.place.jobs);
  EXPECT_EQ(p.totals.assigned.jobs[unsigned(Sector::Industrial)], 0u);
}

TEST(MetroPlanning, HousingOnConstrainedLandDoesNotDisplaceRequiredJobs) {
  GlobalConfig config;
  config.world.seed = 98765;
  auto g = planSettlements(config);
  for (auto id : {7082276241543960603ULL, 9605680624168113275ULL}) {
    auto p = plan(g, id);
    EXPECT_EQ(p.totals.assigned.residents, p.place.residents);
    EXPECT_EQ(p.totals.assigned.employment(), p.place.jobs);
    EXPECT_GE(p.totals.capacity.employment(), p.place.jobs);
    EXPECT_GT(p.totals.services, 0u);
    EXPECT_GT(p.totals.publicSpace, 0.);
    Id homes = 0;
    for (auto &district : p.districts) {
      if (district.role == Function::Industry ||
          district.role == Function::Logistics) {
        EXPECT_EQ(district.totals.capacity.residents, 0u);
      }
      for (auto i : district.cells)
        for (auto &lot : generate(p, i).lots) {
          auto &b = lot.building;
          if (b.use == Use::Apartment || b.use == Use::House)
            homes +=
                Id(measuredFloorArea(b) * (b.floors < 5 ? .82 : .67) / 32.);
        }
    }
    EXPECT_EQ(homes, p.totals.capacity.residents);
  }
}
TEST(MetroPlanning, VillageServicesShareOneMarketCenter) {
  GlobalConfig config;
  config.world.seed = 123;
  auto p = plan(planSettlements(config), 2868774288593816941ULL);
  ASSERT_EQ(p.place.type, SettlementType::Village);
  ASSERT_EQ(p.districts.size(), 1u);
  EXPECT_EQ(p.totals.assigned.residents, p.place.residents);
  EXPECT_EQ(p.totals.assigned.employment(), p.place.jobs);
  EXPECT_GT(p.totals.assigned.jobs[unsigned(Sector::PublicService)], 0u);
  EXPECT_GT(p.totals.assigned.jobs[unsigned(Sector::Commercial)], 0u);
  EXPECT_GT(p.totals.services, 0u);
  EXPECT_EQ(p.continuity.roadComponents, 1u);
}
TEST(MetroPlanning, Xiangzhou) {
  auto p = plan(study("xiangzhou"));
  EXPECT_EQ(p.policy.identity, Identity::Xiangzhou);
  EXPECT_EQ(p.place.residents, 1443500u);
  EXPECT_NEAR(p.continuity.jurisdiction / km2, 539.76, .3);
  EXPECT_DOUBLE_EQ(study("xiangzhou").options.target, 0.);
  verify(p);
  banks(p);
  EXPECT_GT(p.continuity.bridges, 0u);
  EXPECT_GT(p.continuity.farmHaul.contacts, 0u);
  EXPECT_GT(p.crops[unsigned(Crop::Rice)].area, 0.);
  EXPECT_GT(p.crops[unsigned(Crop::Fruit)].area, 0.);
  EXPECT_GT(p.region.features.temperature, 293.);
  double shore = 0.;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (c.pattern == Pattern::Outside)
      continue;
    for (unsigned dir = 0; dir < 4; ++dir) {
      auto j = p.neighbor(i, dir);
      if (j != none && p.cells[j].terrain == GroundType::Ocean)
        shore += glm::distance(c.corners[dir], c.corners[(dir + 1) % 4]);
    }
  }
  EXPECT_GT(shore, 40000.);
  EXPECT_EQ(p.continuity.unreachableFields, 0u);
  auto [valley, ridge] =
      std::ranges::minmax_element(p.cells, {}, &Neighborhood::position);
  EXPECT_LT(valley->position, -.5);
  EXPECT_GT(ridge->position, .5);
  for (auto &cell : p.cells) {
    ASSERT_GE(cell.relief, 0.f);
    ASSERT_LE(cell.relief, 1.f);
  }
  EXPECT_TRUE(std::ranges::contains(p.cells, GroundType::Mountain,
                                    &Neighborhood::terrain));
}
TEST(MetroPlanning, Shenzhen) {
  auto p = plan(study("shenzhen"));
  EXPECT_EQ(p.policy.identity, Identity::Shenzhen);
  EXPECT_EQ(p.place.residents, 18248500u);
  EXPECT_NEAR(p.continuity.jurisdiction / km2, 1997.47, .3);
  EXPECT_NEAR(p.continuity.development / km2, 1130.74, .3);
  EXPECT_NEAR(p.continuity.built / km2, 987.31, .3);
  EXPECT_EQ(p.budget.rural.basis, RuralBasis::Survey);
  EXPECT_EQ(p.budget.rural.year, 2019u);
  EXPECT_GT(p.continuity.bridges, 0u);
  EXPECT_GT(p.crops[unsigned(Crop::Rice)].area, 0.);
  EXPECT_GT(p.crops[unsigned(Crop::Fruit)].area, 0.);
  EXPECT_TRUE(std::ranges::contains(p.cells, GroundType::Mountain,
                                    &Neighborhood::terrain));
  EXPECT_NEAR(p.continuity.cropland / km2, 2844.74 / 100., .14);
  EXPECT_NEAR(p.continuity.garden / km2, 11345.51 / 100., .14);
  EXPECT_NEAR(p.continuity.woodland / km2, 64323.61 / 100., .14);
  verify(p);
  streetWalls(p);
}
TEST(MetroPlanning, ZhuhaiAndItsThreeDistrictsUseSeparateCatchments) {
  auto &all = study("zhuhai");
  Id residents = 0;
  double land = 0., urban = 0.;
  double cropland = 0., garden = 0.;
  std::set<Id> revisions;
  for (auto key : {"xiangzhou", "doumen", "jinwan", "zhuhai"}) {
    SCOPED_TRACE(key);
    auto &ref = study(key);
    ASSERT_TRUE(ref.referenceUrbanPercent);
    EXPECT_EQ(ref.options.target, 0.);
    EXPECT_EQ(ref.options.rural.basis, RuralBasis::ProtectionAndOrchards);
    EXPECT_EQ(ref.options.rural.year, 2024u);
    if (&ref != &all) {
      cropland += ref.options.rural.cropland;
      garden += ref.options.rural.garden;
      residents += ref.catchment;
      land += ref.options.jurisdiction;
      urban += ref.catchment * *ref.referenceUrbanPercent / 100.;
      EXPECT_EQ(ref.options.development, 0.);
    }
    auto p = plan(ref);
    EXPECT_TRUE(revisions.insert(p.revision).second);
    EXPECT_NEAR(p.continuity.jurisdiction / km2, ref.options.jurisdiction, .3);
    EXPECT_EQ(p.place.residents, ref.catchment);
    EXPECT_EQ(p.totals.assigned.residents, ref.catchment);
    EXPECT_EQ(p.totals.assigned.employment(), p.place.jobs);
    ASSERT_NO_FATAL_FAILURE(transport(p));
    ASSERT_NO_FATAL_FAILURE(fabric(p));
    streetWalls(p);
    if (ref.key == "zhuhai") {
      EXPECT_NEAR(p.continuity.development / km2, 525.16, .3);
      EXPECT_GT(p.continuity.bridges, 0u);
    }
    if (ref.key == "doumen") {
      EXPECT_NEAR(p.continuity.cropland / km2, 59.06 * 123530. / 230644., .14);
      EXPECT_NEAR(p.continuity.garden / km2, 31341. / 1500., .14);
      EXPECT_GT(p.continuity.bridges, 0u);
    }
    if (ref.key == "jinwan") {
      EXPECT_GT(p.continuity.water, .10 * p.continuity.jurisdiction);
    }
  }
  EXPECT_EQ(residents, 2543100u);
  EXPECT_EQ(residents, all.catchment);
  EXPECT_NEAR(land, 1725.07, 1.e-6);
  EXPECT_NEAR(land, all.options.jurisdiction, 1.e-6);
  EXPECT_NEAR(cropland, 59.06, 1.e-8);
  EXPECT_NEAR(cropland, all.options.rural.cropland, 1.e-8);
  EXPECT_NEAR(garden, (71789. + 206.) / 1500., 1.e-8);
  EXPECT_NEAR(garden, all.options.rural.garden, 1.e-8);
  // The district-level rates are published rounded to hundredths.
  EXPECT_NEAR(urban, 2313300., 150.);
}

TEST(MetroPlanning, Guangxi) {
  for (auto key : {"guilin", "liuzhou", "nanning"}) {
    SCOPED_TRACE(key);
    const auto &ref = study(key);
    auto p = plan(ref);
    EXPECT_EQ(p.policy.identity, ref.identity);
    EXPECT_EQ(p.place.residents, ref.catchment);
    EXPECT_NEAR(p.continuity.jurisdiction / km2, ref.options.jurisdiction, .3);
    EXPECT_NEAR(p.continuity.built / km2, ref.options.target, .3);
    EXPECT_GT(p.continuity.main, .9 * p.continuity.built);
    EXPECT_GT(p.continuity.bridges, 0u);
    if (ref.identity == Identity::Nanning) {
      std::set<unsigned> markets;
      for (auto &c : p.cells)
        if (c.pattern == Pattern::Farmland)
          markets.insert(c.farmService);
      EXPECT_GT(markets.size(), 12u);
      EXPECT_LT(p.continuity.farmHaul.p95, 18000.);
      EXPECT_EQ(p.continuity.unreachableFields, 0u);
    }
    verify(p);
    streetWalls(p);
  }
}
} // namespace
} // namespace omg::city::metro
