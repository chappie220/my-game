#include "engine/settlement/metro/stages.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>

namespace omg::city::metro {
namespace {
using enum Function;
using Clock = std::chrono::steady_clock;

Zone designation(const Plan &p, const Neighborhood &c, const Block &b) {
  auto function = p.districts[c.district].role;
  auto roll = double(derive(b.id, 965) % 1000) / 1000.;
  if (p.scale == Scale::Village)
    return roll < .18 ? Zone::Mixed : Zone::Residential;
  switch (function) {
  case Core:
    return roll < .56 ? Zone::Commercial : Zone::Mixed;
  case Industry:
  case Logistics:
    return roll < .12 && c.urban() ? Zone::Commercial : Zone::Industrial;
  case Agriculture:
    return Zone::Agricultural;
  case Village:
    return roll < .18 ? Zone::Agricultural : Zone::Residential;
  case Education:
  case Health:
  case Government:
    if (roll < .39)
      return Zone::Public;
    break;
  case Transit:
    return roll < .24  ? Zone::Public
           : roll < .7 ? Zone::Commercial
                       : Zone::Mixed;
  case Commercial:
    return roll < .67 ? Zone::Commercial : Zone::Mixed;
  case Historic:
    return roll < .62 ? Zone::Mixed : Zone::Residential;
  case Waterfront:
    if (roll < .21)
      return Zone::Commercial;
    break;
  default:
    break;
  }
  double mix = .09 + .25 * c.transit + .13 * p.policy.demand.commerce;
  if (roll < .05)
    return Zone::Public;
  if (roll < mix)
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
  Point central;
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
    if (i == center.cell && ordinal == 0 && c.blockCount >= 4 &&
        d.role != Industry && d.role != Logistics)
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
    auto pos = (p.nodes[b.nodes[0]].point + p.nodes[b.nodes[2]].point) * .5;
    if (c.urban() && i != p.core && glm::distance(pos, central) < parkRadius)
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
  if (std::abs(l - w) < .14 * w && b.id % 4 == 1)
    b.axis = 1 - b.axis;
  double target = b.use == Zone::Industrial     ? 76.
                  : b.use == Zone::Agricultural ? 86.
                  : b.use == Zone::Public       ? 57.
                  : role == Historic            ? 21.
                  : b.use == Zone::Commercial   ? 39.
                  : role == LowDensity || role == Village
                      ? 33.
                      : 34. + 8. * b.density;
  target *= 1. + .16 * (p.policy.architecture.footprint[2] -
                        p.policy.architecture.footprint[0]);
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
    c.density =
        std::clamp(.86 * c.density + .12 * c.access + .09 * c.transit, .06, 1.);
    double developed = 0.;
    for (unsigned k = 0; k < c.blockCount; ++k) {
      auto &b = p.blocks[c.firstBlock + k];
      b.space = parks.choose(i, b, k);
      if (b.space != Space::None) {
        b.use = Zone::Public;
        c.totals.publicSpace += b.area;
        continue;
      }
      b.use = designation(p, c, b);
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
