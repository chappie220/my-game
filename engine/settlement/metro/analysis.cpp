#include "engine/settlement/metro/plan.hpp"
#include <algorithm>
#include <map>
#include <numbers>
#include <numeric>
#include <set>

namespace omg::city::metro {
namespace {
class Components {
  std::vector<unsigned> parents;

public:
  explicit Components(size_t n) : parents(n) {
    std::iota(parents.begin(), parents.end(), 0);
  }
  unsigned find(unsigned i) {
    while (i != parents.at(i)) {
      parents[i] = parents[parents[i]];
      i = parents[i];
    }
    return i;
  }
  void join(unsigned a, unsigned b) {
    auto i = find(a), j = find(b);
    parents[std::max(i, j)] = std::min(i, j);
  }
  unsigned count() {
    unsigned result = 0;
    for (unsigned i = 0; i < parents.size(); ++i)
      result += i == parents[i];
    return result;
  }
};
struct Address {
  glm::dvec3 up;
  planet::Tile tile, region;
};
Gradient gradient(std::vector<double> &samples) {
  if (samples.empty())
    return {};
  std::ranges::sort(samples);
  auto count = unsigned(samples.size());
  return {count, std::accumulate(samples.begin(), samples.end(), 0.) / count,
          samples[count - 1 - count / 20], samples.back()};
}
struct Average {
  double sum{}, area{};
  void add(double v, double w) {
    sum += v * w;
    area += w;
  }
  double value() const { return area > 0. ? sum / area : 0.; }
};

void haulage(const Plan &p, std::span<const double> lengths,
             Components &network, unsigned core, Continuity &out) {
  std::vector<double> steps(p.cells.size()), trips;
  for (auto &leg : p.farmLegs) {
    auto &cell = p.cells.at(leg.cell);
    unsigned node = cell.node;
    double distance = 0.;
    for (auto i : leg.streets) {
      auto &s = p.streets.at(i);
      if (s.crossing != Crossing::Surface || (s.a != node && s.b != node)) {
        node = none;
        break;
      }
      node = s.a == node ? s.b : s.a;
      distance += lengths[i];
    }
    if (node != none && node == p.cells.at(cell.farmParent).node &&
        network.find(node) == core)
      steps[leg.cell] = distance;
  }
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (c.pattern != Pattern::Farmland)
      continue;
    unsigned here = i;
    double haul = 0.;
    for (size_t n = 0; n < p.farmLegs.size() && here != c.farmService; ++n) {
      if (here >= steps.size() || !steps[here])
        break;
      haul += steps[here];
      here = p.cells[here].farmParent;
    }
    if (here == c.farmService && here < p.cells.size() &&
        p.cells[here].built() && haul > 0.)
      trips.push_back(haul);
    else
      ++out.unreachableFields;
  }
  out.farmHaul = gradient(trips);
}
} // namespace

Continuity analyze(const Plan &p) {
  Continuity out;
  if (p.core >= p.cells.size() || p.nodes.empty())
    throw std::invalid_argument("incomplete metropolitan network");
  Components network(p.nodes.size()), decks(p.nodes.size());
  std::vector<Address> addresses;
  std::set<planet::Tile> tiles;
  addresses.reserve(p.nodes.size());
  for (auto &v : p.nodes) {
    auto up = p.up(v.point);
    auto tile = planet::locate(up, 12);
    tiles.insert(tile);
    addresses.push_back({up, tile, planet::locate(up, p.region.tile.level)});
  }
  out.planetTiles = unsigned(tiles.size());
  std::vector<double> lengths;
  lengths.reserve(p.streets.size());
  for (auto &e : p.streets) {
    network.join(e.a, e.b);
    auto &a = addresses[e.a], &b = addresses[e.b];
    out.crossTileEdges += a.tile != b.tile;
    out.crossRegionEdges += a.region != b.region;
    auto &na = p.nodes[e.a], &nb = p.nodes[e.b];
    auto length = std::hypot(planet::arcDistance(a.up, b.up, p.world.radius),
                             na.elevation - nb.elevation);
    lengths.push_back(length);
    out.roadLength += length;
    if (e.farmTrack)
      out.farmTrackLength += length;
    if (e.crossing == Crossing::RiverBridge)
      decks.join(e.a, e.b);
    if (e.kind == StreetClass::Ramp && na.elevated != nb.elevated)
      ++out.ramps;
  }
  out.roadComponents = network.count();
  unsigned core = network.find(p.cells[p.core].node);
  haulage(p, lengths, network, core, out);
  out.nearestCenter = std::numeric_limits<double>::infinity();
  for (auto &s : p.centers) {
    auto &c = p.cells.at(s.cell);
    out.unreachableCenters += c.node == none || network.find(c.node) != core;
    for (auto &other : p.centers) {
      if (s.id >= other.id)
        continue;
      double meters = planet::arcDistance(
          p.up(c.center), p.up(p.cells.at(other.cell).center), p.world.radius);
      out.nearestCenter = std::min(out.nearestCenter, meters);
      out.farthestCenter = std::max(out.farthestCenter, meters);
    }
  }
  if (!std::isfinite(out.nearestCenter))
    out.nearestCenter = 0.;

  // The urban land test is deliberately independent of the road connectivity
  // test. A lone radial highway to a village never joins the two footprints.
  std::vector<double> area(p.cells.size()), heights(p.cells.size());
  std::vector<bool> served(p.cells.size(), true);
  // Each shared street quarter is an actual edge referenced by two blocks.
  // Count only opposite owners. Internal streets cannot close a missing seam.
  std::vector<unsigned> owner(p.streets.size(), none);
  std::vector<std::array<unsigned, 2>> frontage(p.cells.size());
  double radius = std::sqrt(p.budget.target * 1.e6 / std::numbers::pi);
  Average inner, outer;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (c.pattern == Pattern::Outside)
      continue;
    out.jurisdiction += c.area;
    if (c.development)
      out.development += c.area;
    if (c.terrain != GroundType::Land)
      out.protectedArea += c.area;
    if (c.terrain == GroundType::River || c.terrain == GroundType::Wetland)
      out.water += c.area;
    if (c.pattern == Pattern::Farmland)
      out.farmland += c.area;
    if (c.rural == RuralUse::Cropland)
      out.cropland += c.area;
    if (c.rural == RuralUse::Garden)
      out.garden += c.area;
    if (c.rural == RuralUse::Woodland)
      out.woodland += c.area;
    if (!c.built())
      continue;
    double reach = glm::distance(c.center, p.cells[p.core].center) / radius;
    for (auto &b : p.blocksOf(i)) {
      if (!b.buildings && b.space == Space::None)
        continue;
      double size = p.area(p.outline(b));
      area[i] += size;
      heights[i] += b.meanHeight * b.buildings;
      out.built += size;
      if (b.space != Space::None)
        out.publicSpace += size;
      bool accessible = std::ranges::all_of(
          b.nodes, [&](unsigned v) { return network.find(v) == core; });
      if (!accessible) {
        ++out.disconnectedBlocks;
        served[i] = false;
      }
      if (c.urban()) {
        for (unsigned side = 0; side < 4; ++side)
          for (auto edge : {b.frontage[side], b.otherFrontage[side]}) {
            if (edge == none ||
                p.streets.at(edge).crossing != Crossing::Surface)
              continue;
            auto &first = owner.at(edge);
            if (first != none && first != i) {
              for (unsigned dir : {1u, 2u})
                if (p.neighbor(first, dir) == i)
                  ++frontage[first][dir - 1];
            }
            first = i;
          }
        if (reach <= .25)
          inner.add(b.density, size);
        if (reach >= .82)
          outer.add(b.density, size);
      }
    }
  }
  out.coreDensity = inner.value();
  out.fringeDensity = outer.value();
  Components dry(p.cells.size());
  unsigned touching = 0, expected = 0;
  std::vector<double> differences, district, within;
  std::vector<double> deltaHeight[2], far[2], coreHeight;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    if (!p.cells[i].urban() || area[i] == 0.)
      continue;
    for (unsigned dir : {1u, 2u}) {
      auto j = p.neighbor(i, dir);
      if (j == none || !p.cells[j].urban())
        continue;
      ++expected;
      const auto count = frontage[i][dir - 1];
      out.incompleteFrontages += count != 4;
      const auto &a = p.cells[i], &b = p.cells[j];
      if (count) {
        bool boundary = a.district != b.district;
        auto delta = std::abs(a.density - b.density);
        differences.push_back(delta);
        (boundary ? district : within).push_back(delta);
        if (a.totals.buildings && b.totals.buildings) {
          auto h = std::abs(heights[i] / a.totals.buildings -
                            heights[j] / b.totals.buildings);
          deltaHeight[boundary].push_back(h);
          far[boundary].push_back(
              std::abs(a.totals.floors / a.area - b.totals.floors / b.area));
          if (boundary && (a.district == p.cells[p.core].district ||
                           b.district == p.cells[p.core].district))
            coreHeight.push_back(h);
        }
      }
      if (count && area[j] > 0. && served[i] && served[j]) {
        ++touching;
        dry.join(i, j);
      }
    }
  }
  out.adjacentDensity = gradient(differences);
  out.districtDensity = gradient(district);
  out.withinDensity = gradient(within);
  out.withinHeight = gradient(deltaHeight[0]);
  out.districtHeight = gradient(deltaHeight[1]);
  out.coreHeight = gradient(coreHeight);
  out.withinFar = gradient(far[0]);
  out.districtFar = gradient(far[1]);
  out.adjacentShare = expected ? double(touching) / expected : 0.;
  auto areas = [&](Components &groups) {
    std::map<unsigned, double> sums;
    for (unsigned i = 0; i < p.cells.size(); ++i)
      if (p.cells[i].urban() && area[i] > 0.)
        sums[groups.find(i)] += area[i];
    return sums;
  };
  auto land = areas(dry);
  out.dryComponents = unsigned(land.size());
  for (auto &[_, size] : land)
    out.largestDry = std::max(out.largestDry, size);

  // Match each proposed cross-river link against a continuous chain of
  // actual deck edges, independently of alternate paths around the river.
  std::map<std::pair<double, double>, unsigned> endpoints;
  for (auto &e : p.streets)
    if (e.crossing == Crossing::RiverBridge)
      for (unsigned v : {e.a, e.b}) {
        auto q = p.nodes[v].point;
        endpoints.emplace(std::pair{q.x, q.y}, v);
      }
  for (auto &l : p.links) {
    if (l.crossing != Crossing::RiverBridge || l.deck.size() < 2)
      continue;
    auto start = l.deck.front(), end = l.deck.back();
    auto a = endpoints.find({start.x, start.y}),
         b = endpoints.find({end.x, end.y});
    if (a == endpoints.end() || b == endpoints.end() ||
        decks.find(a->second) != decks.find(b->second))
      continue;
    ++out.bridges;
    if (p.cells[l.a].urban() && p.cells[l.b].urban() && served[l.a] &&
        served[l.b])
      dry.join(l.a, l.b);
  }
  auto merged = areas(dry);
  out.mainComponents = unsigned(merged.size());
  out.main = merged[dry.find(p.core)];
  for (auto [_, size] : merged)
    out.componentAreas.push_back(size);
  std::ranges::sort(out.componentAreas, std::greater<>());
  return out;
}
} // namespace omg::city::metro
