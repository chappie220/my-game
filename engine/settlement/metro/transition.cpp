#include "engine/settlement/metro/stages.hpp"
#include <algorithm>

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
} // namespace omg::city::metro
