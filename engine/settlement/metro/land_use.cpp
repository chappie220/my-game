#include "engine/settlement/metro/stages.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <optional>

namespace omg::city::metro {
namespace {
using enum Function;
using Clock = std::chrono::steady_clock;

Zone designation(const Plan &p, const Neighborhood &c, const Block &b,
                 unsigned ordinal) {
  auto function = p.districts[c.district].role;
  auto roll = double(derive(b.id, 965) % 1000) / 1000.;
  if (p.place.type == SettlementType::Farmstead)
    return Zone::Agricultural;
  if (p.scale == Scale::Village) {
    // Reserve a market frontage at the village crossroads. A completely
    // residential roll leaves no local jobs when fields are scarce.
    if (b.cell == p.core && ordinal == 1)
      return Zone::Commercial;
    if (b.cell == p.core && ordinal == 2 &&
        p.place.type == SettlementType::Village)
      return Zone::Public;
    return roll < .18 ? Zone::Mixed : Zone::Residential;
  }
  // Freight access and agricultural land are hard constraints. Elsewhere,
  // apply the same probability law on both sides of a district boundary.
  if (function == Industry || function == Logistics)
    return roll < .12 && c.urban() ? Zone::Commercial : Zone::Industrial;
  if (function == Agriculture)
    return Zone::Agricultural;
  if (function == Village) {
    // A shop, service building and loading yard each have an address on
    // the actual market junction. Keep the remaining frontage for homes.
    if (p.centers[p.districts[c.district].center].cell == b.cell) {
      if (b.nodes[3] == c.node)
        return Zone::Commercial;
      if (b.nodes[0] == c.node)
        return Zone::Public;
      if (b.nodes[1] == c.node)
        return Zone::Agricultural;
    }
    return roll < .18 ? Zone::Agricultural : Zone::Residential;
  }
  auto &d = p.districts[c.district];
  auto &f = p.fabric[c.fabric];
  if (p.centers[d.center].cell == b.cell &&
      ordinal == (c.blockCount > 1 ? 1u : 0u)) {
    if (function == Education || function == Health || function == Government ||
        function == Transit)
      return Zone::Public;
    if (function == Core || function == Commercial)
      return Zone::Commercial;
  }
  double services = .035 + .34 * f.civic + .18 * f.hub;
  double shops = .43 * f.retail + .31 * f.hub + .09 * f.waterfront +
                 .09 * f.freight + .06 * c.transit;
  double mixed = .065 + .18 * c.transit + .12 * p.policy.demand.commerce +
                 .26 * f.retail + .33 * f.historic + .15 * f.hub -
                 .08 * f.fringe;
  if (roll < services)
    return Zone::Public;
  if (roll < services + shops)
    return Zone::Commercial;
  if (roll < services + shops + mixed)
    return Zone::Mixed;
  return Zone::Residential;
}

bool against(const Plan &p, const Neighborhood &c, const Block &b,
             unsigned edge) {
  auto q = p.nodes[b.nodes[edge]].point;
  auto u = glm::normalize(c.corners[(edge + 1) % 4] - c.corners[edge]);
  return std::abs(glm::dot(q - c.corners[edge], Point{-u.y, u.x})) < .001;
}

struct OpenSpace {
  std::optional<Point> central;
  double parkRadius{};
  const Plan &p;
  explicit OpenSpace(const Plan &plan) : p(plan) {
    // A central park serves the core without occupying the busiest junction.
    // Choose a real site from the existing fabric, away from the freight belt.
    double radius = std::sqrt(p.budget.target * 1.e6 / std::numbers::pi);
    parkRadius =
        std::clamp(std::sqrt(double(p.place.residents)) * .136, 100., 680.);
    double best = 1.e20;
    for (auto &c : p.cells) {
      if (!c.urban() || c.district == none)
        continue;
      auto use = p.districts[c.district].role;
      if (use == Industry || use == Logistics)
        continue;
      double distance = glm::distance(c.center, p.cells[p.core].center);
      double cost = std::abs(distance - .19 * radius) +
                    radius * (c.slope - .045 * c.waterfront);
      if (cost < best) {
        central = c.center;
        best = cost;
      }
    }
  }
  Space choose(unsigned i, const Block &b, unsigned ordinal) const {
    auto &c = p.cells[i];
    auto &d = p.districts[c.district];
    auto &center = p.centers[d.center];
    if (c.pattern == Pattern::Farm || p.scale == Scale::Village)
      return Space::None;
    if (i == center.cell && c.blockCount >= 4 && d.role != Industry &&
        d.role != Logistics &&
        (d.role == Village ? b.nodes[2] == c.node : ordinal == 0))
      return Space::Plaza;
    if (c.waterfront)
      for (unsigned j = 0; j < 4; ++j) {
        auto k = p.neighbor(i, j);
        if (k == none)
          continue;
        auto kind = p.cells[k].terrain;
        if ((kind == GroundType::Wetland || kind == GroundType::River ||
             kind == GroundType::Ocean) &&
            against(p, c, b, j))
          return Space::WaterfrontPark;
      }
    if (d.role == Industry || d.role == Logistics)
      return ordinal == 2 && i == center.cell ? Space::DistrictPark
                                              : Space::None;
    if (d.role == Village) {
      if (i == center.cell)
        return ordinal == c.blockCount - 1 ? Space::NeighborhoodGreen
                                           : Space::None;
      return ordinal == unsigned(derive(c.id, 966) % c.blockCount)
                 ? Space::NeighborhoodGreen
                 : Space::None;
    }
    auto pos = (p.nodes[b.nodes[0]].point + p.nodes[b.nodes[2]].point) * .5;
    // This urban, non-industrial cell was itself eligible in the site search.
    if (c.urban() && i != p.core && glm::distance(pos, central.value()) < parkRadius)
      return Space::CentralPark;
    if (i == center.cell && ordinal == c.blockCount - 1)
      return Space::DistrictPark;
    // Continuous green spines between neighborhood parks. Their location is
    // tied to the street lattice, never to a page request or failed lot.
    int x = int(i % p.side) - int(p.side / 2);
    if (c.urban() && (x + 5) % 17 == 0 && against(p, c, b, 3))
      return Space::GreenCorridor;
    if (d.role == Ecology && ordinal % 3 == 0)
      return Space::GreenCorridor;
    unsigned trigger = unsigned(derive(c.id, 966) % c.blockCount);
    if (ordinal != trigger || i == p.core)
      return Space::None;
    auto roll = double(derive(c.id, 967) % 1000) / 1000.;
    if (roll < .073)
      return Space::Sports;
    if (roll < .28)
      return Space::CommunityPark;
    if (roll < .33 + .49 * p.policy.demand.green)
      return Space::NeighborhoodGreen;
    return Space::None;
  }
};

void allocateLots(const Plan &p, const Neighborhood &c, Block &b) {
  auto role = p.districts[c.district].role;
  double w = 0., l = 0.;
  auto length = [&](unsigned j) {
    return glm::distance(p.nodes[b.nodes[j]].point,
                         p.nodes[b.nodes[(j + 1) % 4]].point);
  };
  w = length(0) + length(2);
  l = length(1) + length(3);
  // Prefer the long frontage. Frontage along active transit streets can
  // overrule a small aspect difference. Arterial rights of way are excluded.
  auto merit = [&](unsigned j) {
    auto &road = p.streets[b.frontage[j]];
    return .13 * road.transit +
           .09 * road.freight * (b.use == Zone::Industrial);
  };
  b.axis =
      l * (1. + merit(1) + merit(3)) > w * (1. + merit(0) + merit(2)) ? 1 : 0;
  if (p.place.type == SettlementType::Farmstead) {
    b.lots = {1, 1};
    return;
  }
  if (std::abs(l - w) < .14 * w && b.id % 4 == 1)
    b.axis = 1 - b.axis;
  auto &f = p.fabric[c.fabric];
  double target = 34. + 8. * b.density;
  if (b.use == Zone::Industrial)
    target = 76.;
  else if (b.use == Zone::Agricultural)
    target = 86.;
  else if (b.use == Zone::Public)
    target = 57.;
  else {
    if (b.use == Zone::Commercial)
      target = 39. + 6. * f.skyline;
    target = std::lerp(target, 33., role == Village ? 1. : f.low);
    target = std::lerp(target, 21., f.historic);
  }
  auto &a = f.architecture;
  target *= 1. + .16 * (a.footprint[2] - a.footprint[0]);
  for (unsigned j = 0; j < 2; ++j) {
    unsigned side = b.axis + 2 * j;
    double frontage = length(side) - b.halfWidth[(side + 1) % 4] -
                      b.halfWidth[(side + 3) % 4] - 5.;
    b.lots[j] = unsigned(std::clamp(std::round(frontage / target), 1., 12.));
  }
}
} // namespace

void program(Plan &p) {
  auto start = Clock::now();
  streetDensity(p);
  OpenSpace parks(p);
  for (auto &s : p.streets) {
    auto d = p.cells[s.cell].district;
    if (d != none)
      ++p.districts[d].streets;
  }
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (!c.built())
      continue;
    double developed = 0.;
    for (unsigned k = 0; k < c.blockCount; ++k) {
      auto &b = p.blocks[c.firstBlock + k];
      b.space = parks.choose(i, b, k);
      if (b.space != Space::None) {
        b.use = Zone::Public;
        c.totals.publicSpace += b.area;
        continue;
      }
      b.use = designation(p, c, b, k);
      double service = 0.;
      for (auto j : b.frontage) {
        auto &s = p.streets[j];
        service = std::max(service, s.railReserve                      ? .115
                                    : s.transit                        ? .08
                                    : s.kind <= StreetClass::Secondary ? .045
                                                                       : 0.);
      }
      double lotFactor = std::clamp((b.area - 19000.) / 300000., -.035, .105);
      b.density = std::clamp(c.density + service - lotFactor, .05, 1.);
      allocateLots(p, c, b);
      developed += b.area;
    }
    auto &d = p.districts[c.district];
    d.density += c.density * developed / d.area;
  }
  p.ms.parcels =
      std::chrono::duration<double, std::milli>(Clock::now() - start).count();
  balance(p);
}
} // namespace omg::city::metro
