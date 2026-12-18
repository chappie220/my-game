#include "engine/energy/grid.hpp"
#include <cassert>
namespace omg::energy {
Grid::Balance Grid::run(std::span<Generator> sources, double cityMW,
                        double transitMW, double factoryMW) const {
  assert(transmission && substation && terminal && hvMW >= 0 && feederMW >= 0 &&
         cityMW >= 0 && transitMW >= 0 && factoryMW >= 0);
  double request = cityMW + transitMW + factoryMW;
  double limit = std::min({request, hvMW, feederMW}), available = 0;
  Cause cause = hvMW < request && hvMW <= feederMW ? Cause::Transmission
                                                   : Cause::Substation;
  for (auto &g : sources) {
    g.dispatch(limit - available);
    available += g.outputMW;
  }
  if (available < limit) {
    cause = Cause::Generation;
    for (auto &g : sources) {
      if (g.condition == Condition::Fault) {
        cause = Cause::Fault;
        break;
      }
      if (g.condition == Condition::Maintenance)
        cause = Cause::Maintenance;
    }
  }
  // Firm municipal service, then transit, then interruptible production.
  double blocks = std::min(cityMW, available),
         rail = std::min(transitMW, available - blocks);
  bool served = available >= request;
  return {blocks,
          rail,
          served ? factoryMW : available - blocks - rail,
          available,
          request - available,
          served          ? State::Normal
          : available > 0 ? State::Brownout
                          : State::Blackout,
          served ? Cause::None : cause};
}
} // namespace omg::energy
