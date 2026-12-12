#include "engine/settlement/irrigation.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <tuple>

namespace omg::city {
namespace {
struct SurveyedPlot {
  Field *field;
  Point inlet, outlet, bank;
  double high, low;
};

struct Farm {
  Point source{}, reservoir{}, pump{};
  bool intake{};
  double capacity{}, head{};
  std::vector<SurveyedPlot> plots;
};

// Draw from a surveyed channel near a plot edge or drill into sufficiently
// shallow groundwater. Flood and unsuitable bank sites cannot host wells.
void consider(Farm &farm, const Grid &g, const SurveyedPlot &plot) {
  const Point bank = plot.bank;
  auto ground = g(bank);
  if (ground.water > .1 || ground.river >= .5 || ground.flood >= .65 ||
      ground.slope > .14 || ground.stability < .35)
    return;
  auto candidate = [&](Point source, bool intake, double head, double yield) {
    if (yield > farm.capacity) {
      farm.source = source;
      farm.intake = intake;
      farm.head = head;
      farm.capacity = yield;
      farm.pump = glm::mix(bank, plot.inlet, .30);
      farm.reservoir = glm::mix(bank, plot.inlet, .62);
    }
  };
  auto depth = ground.groundwater;
  if (depth >= .2 && depth < 7.95 && ground.soil >= .2)
    candidate(bank, false, ground.height - depth,
              120000. * ground.soil * (1. - depth / 9.));
  // Only a locally incised channel qualifies. Open sea is not a freshwater
  // source.
  for (Point step : {Point{2, 0}, Point{-2, 0}, Point{0, 2}, Point{0, -2}})
    for (int i = 1; i <= 8; ++i) {
      Point p = bank + double(i) * step;
      if (std::max(std::abs(p.x), std::abs(p.y)) > g.extent())
        break;
      auto c = g(p);
      if (c.river >= .5 && c.water < .5 && c.height > 2.)
        candidate(p, true, c.height, 180000. * c.river);
    }
}

// Use the field's highest corner, a downhill edge and the lowest corner for
// distribution and drainage. Farm identities refer to fixed 144 m catchments.
Id locateFarm(const Layout &l, const Grid &grid, Field &f,
              std::map<Id, Farm> &farms) {
  auto &b = f.boundary;
  if (b.size() < 3 ||
      !(f.area > 0 && std::isfinite(f.area) && f.suitability >= 0 &&
        f.suitability <= 1 && f.irrigation >= 0 && std::isfinite(f.irrigation)))
    throw std::invalid_argument("invalid irrigation field");
  Point center{};
  unsigned high = 0, low = 0;
  double h = -std::numeric_limits<double>::infinity(), lo = -h;
  for (unsigned i = 0; i < b.size(); ++i) {
    const double z = grid(b[i]).height;
    center += b[i];
    if (z > h) {
      high = i;
      h = z;
    }
    if (z <= lo) {
      low = i;
      lo = z;
    }
    if (glm::length(b[i] - b[(i + 1) % b.size()]) < 1.e-6)
      throw std::invalid_argument("degenerate field margin");
  }
  center /= double(b.size());
  auto address = [](double v) { return Id(std::floor(v / 144.) + 16.); };
  Id id = derive(l.id, 920, address(center.x) * 32 + address(center.y));
  if (f.irrigation > 0) {
    auto &site = farms[id];
    auto next = b[(high + 1) % b.size()],
         prev = b[(high + b.size() - 1) % b.size()];
    if (grid(next).height > grid(prev).height)
      std::swap(next, prev);
    SurveyedPlot plot{&f, b[high], b[low], glm::mix(b[high], prev, .8), h, lo};
    // Keep the well and reservoir on the opposite margin from the canal.
    consider(site, grid, plot);
    plot.bank = glm::mix(b[high], next, .55);
    site.plots.push_back(plot);
  }
  return id;
}
} // namespace

Irrigation irrigate(const Layout &layout, const Grid &grid,
                    std::vector<Field> &fields, double supply) {
  if (!(supply >= 0. && std::isfinite(supply)))
    throw std::invalid_argument("invalid irrigation supply");
  std::vector<Field *> order;
  for (auto &field : fields)
    order.push_back(&field);
  std::ranges::sort(order, {}, &Field::id);
  std::map<Id, Farm> farms;
  std::vector<Id> assignments;
  Irrigation net;
  for (size_t i = 0; i < order.size(); ++i) {
    auto &f = *order[i];
    if (i && f.id == order[i - 1]->id)
      throw std::invalid_argument("duplicate irrigation field");
    net.demand += f.irrigation;
    if (!std::isfinite(net.demand))
      throw std::invalid_argument("irrigation demand overflow");
    assignments.push_back(locateFarm(layout, grid, f, farms));
  }
  for (size_t i = 0; i < order.size(); ++i)
    order[i]->farm = assignments[i];
  for (auto &[id, farm] : farms) {
    auto &plots = farm.plots;
    if (plots.empty())
      continue;
    std::ranges::sort(plots, {}, [](auto &p) {
      return std::pair{-p.field->suitability, p.field->id};
    });
    auto node = [&](Id parent, Point p, WaterPoint type, double z, Id field = 0,
                    double storage = 0.) {
      net.nodes.push_back({derive(parent, 921, unsigned(type)), id, field, p,
                           type, z, storage});
      return unsigned(net.nodes.size() - 1);
    };
    auto link = [&](unsigned from, unsigned to, WaterLink type, double capacity,
                    double flow) {
      net.links.push_back(
          {derive(net.nodes[to].id, 922), from, to, type, capacity, flow});
    };
    net.capacity = std::min(supply, net.capacity + farm.capacity);
    const double budget = std::min(farm.capacity, supply - net.delivered);
    double used = 0.;
    const double level = grid(farm.reservoir).height;
    for (auto &p : plots) {
      auto &f = *p.field;
      if (f.irrigation > budget - used || f.irrigation > 30000. ||
          std::max(level, p.high) - farm.head > 28.) {
        f.practice = Practice::Fallow;
        f.irrigation = 0.;
      }
      used += f.irrigation;
    }
    if (used <= 0.)
      continue;
    net.delivered += used;
    auto source =
        node(id, farm.source,
             farm.intake ? WaterPoint::Intake : WaterPoint::Well, farm.head);
    auto pump = node(id, farm.pump, WaterPoint::Pump, grid(farm.pump).height);
    auto reservoir =
        node(id, farm.reservoir, WaterPoint::Reservoir, level, 0, used * .25);
    link(source, pump, WaterLink::Supply, budget, used);
    link(pump, reservoir, WaterLink::Pipe, budget, used);
    for (auto &p : plots) {
      auto &f = *p.field;
      if (!f.irrigation)
        continue;
      auto gate = node(f.id, p.inlet, WaterPoint::Gate, p.high, f.id);
      auto bank = node(f.id, p.bank, WaterPoint::Margin,
                       std::min(grid(p.bank).height, p.high), f.id);
      auto drain = node(f.id, p.outlet, WaterPoint::Drain,
                        std::min(p.low, net.nodes[bank].elevation) - .25, f.id);
      link(reservoir, gate, WaterLink::Pipe, 30000., f.irrigation);
      link(gate, bank, WaterLink::Canal, 30000., f.irrigation);
      const double runoff = f.irrigation * (f.practice == Practice::Paddy ? .18
                                            : f.terrace                   ? .06
                                                                          : .1);
      link(bank, drain, WaterLink::Drainage, 6000., runoff);
      net.drainage += runoff;
    }
  }
  return net;
}
} // namespace omg::city
