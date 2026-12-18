#include "engine/energy/distribution.hpp"
#include <stdexcept>
namespace omg::energy {
Distribution Distribution::connect(const city::Utilities &u,
                                   const city::Plant &p) {
  if (!p.operational)
    throw std::logic_error("uncommissioned industrial connection");
  for (auto [kind, id] : {std::pair{city::Utility::Power, p.power.terminal},
                          {city::Utility::Water, p.water.terminal},
                          {city::Utility::Drain, p.drain.terminal}}) {
    auto &network = u.networks[unsigned(kind)];
    if (!std::ranges::any_of(network.nodes, [&](auto &n) {
          return n.id == id && n.building == p.building;
        }))
      throw std::logic_error("missing commissioned terminal");
  }
  auto node = [&](unsigned i) { return city::derive(p.id, 1480, i); };
  auto &power = u.networks[unsigned(city::Utility::Power)];
  // Existing feeder serves one city sector alongside 76 MW of regional load.
  return {{node(1), node(2), p.power.terminal, 250, 228},
          node(3),
          node(4),
          76. + (power.served - p.power.served) / 1000.};
}
Allocation Distribution::run(const city::Plant &p, Controls c,
                             double processMW) const {
  using namespace employment;
  std::array<Generator, 2> g{{{Kind::Solar, solarBus, Condition::Online, .75},
                              {Kind::Gas, gasBus,
                               c.shutdown   ? Condition::Maintenance
                               : c.brownout ? Condition::Inspection
                                            : Condition::Online}}};
  auto dispatch = grid;
  if (c.shutdown)
    dispatch.hvMW = 0;
  auto b =
      dispatch.run(g, regionalLoad, 4., processMW + p.power.demand / 1000.);
  unsigned mask = 0;
  auto add = [&](bool blocked, PauseReason r) {
    if (blocked)
      mask |= bit(r);
  };
  double water = c.waterCut ? 0 : p.water.served,
         drain = c.sewerCut ? 0 : p.drain.served;
  double treated = c.noTreatment ? 0 : p.treated,
         recycled = c.wasteFull ? 0 : p.captured;
  add(b.state != State::Normal, PauseReason::Power);
  add(water < p.water.demand, PauseReason::Water);
  add(drain < p.drain.demand, PauseReason::Sewage);
  add(treated + 1e-8 < p.wastewater, PauseReason::Treatment);
  add(recycled < p.captured, PauseReason::Waste);
  add(c.freightCut, PauseReason::Freight);
  add(c.shutdown, PauseReason::Shutdown);
  add(c.pumpFault, PauseReason::Fault);
  return {b,     g[0],  g[1],    b.state == State::Normal ? p.power.served : 0.,
          water, drain, treated, recycled,
          mask};
}
} // namespace omg::energy
