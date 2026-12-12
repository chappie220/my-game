#include "engine/settlement/metro/stages.hpp"
#include <algorithm>
#include <queue>

namespace omg::city::metro {
namespace {
using enum Function;
using Weights = std::array<double, unsigned(Agriculture) + 1>;
struct Influence {
  Weights roles{};
  double density{};
  double fringe{}, shore{};
  void add(const Influence &other, double k) {
    for (unsigned i = 0; i < roles.size(); ++i)
      roles[i] += other.roles[i] * k;
    density += other.density * k;
    fringe += other.fringe * k;
    shore += other.shore * k;
  }
};

// Job-rich secondary centers share an office market with their immediate
// neighbors. Spread that premium along the surveyed street approaches, not
// across open water, cliffs or a motorway bypass. A transfer station anchors
// a smaller cluster than the commercial center, and neither replaces the CBD.
void secondaryMarkets(Plan &p) {
  if (p.scale < Scale::SmallCity)
    return;
  using Step = std::pair<double, unsigned>;
  std::priority_queue<Step, std::vector<Step>, std::greater<>> pending;
  std::vector<double> cost(p.cells.size(), 1.e12);
  for (auto &center : p.centers) {
    if (!center.secondary || !p.cells[center.cell].urban() ||
        (center.role != Commercial && center.role != Transit))
      continue;
    cost[center.cell] = center.role == Commercial ? 0. : .34;
    pending.emplace(cost[center.cell], center.cell);
  }
  double radius =
      std::clamp(std::sqrt(p.budget.target * 1600.), 1.5 * p.pitch, 1900.);
  while (!pending.empty()) {
    auto [distance, i] = pending.top();
    pending.pop();
    if (distance != cost[i] || distance >= 3.)
      continue;
    const auto &c = p.cells[i];
    auto &f = p.fabric[c.fabric];
    auto demand = .58 * glm::smoothstep(30., 120., p.budget.target) *
                  (.54 + .28 * c.transit + .18 * c.access) *
                  (.52 + .48 * std::min(1., f.hub + f.retail));
    f.skyline += (1. - f.skyline) * demand * std::exp(-distance * distance);
    for (unsigned side = 0; side < 4; ++side) {
      auto j = p.neighbor(i, side);
      if (j == none || !p.cells[j].urban())
        continue;
      auto &other = p.cells[j];
      double weight = 1.37 - .22 * (c.transit + other.transit);
      double time =
          distance + weight * glm::distance(c.center, other.center) / radius;
      if (time < cost[j]) {
        cost[j] = time;
        pending.emplace(time, j);
      }
    }
  }
}
} // namespace
// Diffuse soft preferences over traversable neighboring land. A river,
// preserved hillside or industrial exclusion is still a hard constraint.
// Both buffers are keyed by a global signed cell address, never by page order.
void transition(Plan &p, const GlobalPlan &global) {
  std::vector<unsigned> cells;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (!c.built())
      continue;
    c.fabric = unsigned(cells.size());
    cells.push_back(i);
  }
  p.fabric.resize(cells.size());
  std::vector<Influence> data(cells.size()), next(cells.size());
  for (auto i : cells) {
    auto &c = p.cells[i];
    auto &f = p.fabric[c.fabric];
    auto blend = global.sample(p.up(c.center));
    f.architecture = blend.architecture;
    auto &local = data[c.fabric];
    local.density = c.density;
    local.shore = c.waterfront ? 1. : 0.;
    local.roles[unsigned(p.districts[c.district].role)] = 1.;
    // Geography gradually shifts style even inside the same region.
    f.architecture.shade =
        std::clamp(f.architecture.shade + .08 * blend.climate[2], 0., 1.);
    f.architecture.lightness =
        std::clamp(f.architecture.lightness + .05 * blend.geography[0], 0., 1.);
  }
  for (unsigned step = 0; step < 8; ++step) {
    for (auto i : cells) {
      auto &c = p.cells[i];
      auto &value = next[c.fabric];
      value = {};
      double weight = 0.;
      for (unsigned edge = 0; edge < 4; ++edge) {
        auto j = p.neighbor(i, edge);
        if (j == none)
          continue;
        auto &d = p.cells[j];
        if (step < 5 && c.urban() && !d.built() &&
            d.terrain == GroundType::Land && d.pattern != Pattern::Outside)
          value.fringe += .17;
        if (d.pattern != c.pattern)
          continue;
        double w = std::clamp(.16 * p.pitch / glm::distance(c.center, d.center),
                              .11, .19);
        weight += w;
        value.add(data[d.fabric], w);
      }
      value.add(data[c.fabric], 1. - weight);
      value.fringe = std::min(1., value.fringe);
    }
    std::swap(data, next);
  }
  for (auto i : cells) {
    auto &c = p.cells[i];
    auto &f = p.fabric[c.fabric];
    auto &v = data[c.fabric];
    f.core = v.roles[unsigned(Core)];
    f.historic = v.roles[unsigned(Historic)];
    f.retail = v.roles[unsigned(Commercial)] + f.core;
    f.high = v.roles[unsigned(HighDensity)];
    f.civic = v.roles[unsigned(Health)] + v.roles[unsigned(Education)] +
              v.roles[unsigned(Government)];
    f.hub = v.roles[unsigned(Transit)];
    f.freight = v.roles[unsigned(Industry)] + v.roles[unsigned(Logistics)];
    f.waterfront =
        std::clamp(v.shore + .35 * v.roles[unsigned(Waterfront)], 0., 1.);
    f.low = v.roles[unsigned(LowDensity)] + .65 * v.roles[unsigned(Ecology)];
    // An office center and a suburban edge develop together as the market
    // grows. Do not switch both on at the 50 km² classification boundary.
    double maturity = glm::smoothstep(5., 50., p.budget.target);
    f.fringe = v.fringe * maturity;
    double distance = glm::distance(c.center, p.cells[p.core].center);
    f.skyline =
        maturity * std::exp(-distance * distance / (p.budget.target * 1850.));
    if (c.urban()) {
      c.density = std::clamp(std::lerp(c.density, v.density, .82) *
                                 (1. - .48 * f.fringe),
                             .065, 1.);
      f.architecture.balcony = std::clamp(
          f.architecture.balcony + .18 * f.high - .22 * f.retail, 0., 1.);
      f.architecture.timber = std::clamp(
          f.architecture.timber + .23 * f.historic + .08 * f.fringe, 0., 1.);
      f.architecture.pitched = std::clamp(
          f.architecture.pitched + .24 * f.low - .32 * f.core, 0., 1.);
    }
  }
}

void streetDensity(Plan &p) {
  secondaryMarkets(p);
  // Access and transit include neighborhood roads from the other side of a
  // boundary. A bus stop never boosts one entire page and skips its neighbor.
  std::vector<double> served(p.fabric.size());
  for (auto &c : p.cells)
    if (c.built())
      served[c.fabric] = .12 * c.access + .09 * c.transit;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (!c.built())
      continue;
    double value = served[c.fabric];
    for (unsigned dir = 0; dir < 4; ++dir) {
      auto k = p.neighbor(i, dir);
      if (k == none || p.cells[k].pattern != c.pattern)
        continue;
      value += .135 * (served[p.cells[k].fabric] - served[c.fabric]);
    }
    c.density = std::clamp(.86 * c.density +
                               value * (1. - .65 * p.fabric[c.fabric].fringe),
                           .06, 1.);
  }
}

// A smooth density target can still yield a jump in the built street wall.
// A narrow lot may lose floors to slenderness limits, or a freight parcel may
// face a much taller residential block. Compare fitted buildings across all
// shared streets before setting the final apartment and office floor counts.
bool gradeHeights(Plan &p) {
  if (p.budget.target <= 5.)
    return false;
  std::vector<glm::dvec2> actual(p.fabric.size(), glm::dvec2(0.));
  std::vector<unsigned> occupied;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (!c.urban() || !c.totals.buildings)
      continue;
    auto &value = actual[c.fabric];
    for (auto &b : p.blocksOf(i))
      value.x += b.meanHeight * b.buildings;
    value.x /= double(c.totals.buildings);
    value.y = c.totals.floors / c.area;
    occupied.push_back(i);
  }
  auto smooth = actual, next = actual;
  for (unsigned step = 0; step < 3; ++step) {
    for (auto i : occupied) {
      auto &c = p.cells[i];
      auto value = smooth[c.fabric];
      for (unsigned edge = 0; edge < 4; ++edge) {
        auto j = p.neighbor(i, edge);
        if (j == none)
          continue;
        auto &d = p.cells[j];
        if (!d.urban() || !d.totals.buildings)
          continue;
        double contrast =
            glm::smoothstep(.06, .25, std::abs(c.density - d.density));
        double weight = std::clamp(
            .18 * p.pitch / glm::distance(c.center, d.center), .12, .20);
        value += weight * (1. - .6 * contrast) *
                 (smooth[d.fabric] - smooth[c.fabric]);
      }
      next[c.fabric] = value;
    }
    std::swap(smooth, next);
  }
  double maturity = glm::smoothstep(5., 30., p.budget.target);
  bool changed = false;
  for (auto i : occupied) {
    auto k = p.cells[i].fabric;
    auto delta = (smooth[k] - actual[k]) / (actual[k] + glm::dvec2(1.5, .4));
    auto &f = p.fabric[k];
    double limit = 1. + .46 * (1. - f.historic) * (1. - f.freight);
    double factor = std::clamp(1. + 1.14 * delta.x + .08 * delta.y, .54, limit);
    // Don't resurvey a neighborhood to shave a fraction of a storey.
    double meters = std::abs(factor - 1.) * actual[k].x;
    f.heightFactor =
        std::lerp(1., factor, maturity * glm::smoothstep(.9, 2., meters));
    changed |= f.heightFactor != 1.;
  }
  return changed;
}
} // namespace omg::city::metro
