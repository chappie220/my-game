#include "engine/industry/supply_chain.hpp"
#include "engine/core/wide_integer.hpp"
#include <cassert>
#include <set>
namespace omg::industry {
using enum Good;
using namespace employment;
const std::vector<Recipe> &recipes() {
  // Bulk output retains the mass of the inputs. By-products travel in the same
  // lot.
  static const std::vector<Recipe> data{
      {Steel, {Ore, Coal}, 12, .14, 2},
      {Machinery, {Steel}, 4, .05, 3},
      {Cars, {Steel, Plastic, Rubber, Chips}, 5, .06, 3},
      {Ships, {Steel}, 3, .03, 6},
      {Cement, {Limestone}, 3, .03, 2},
      {Building, {Cement, Steel}, 2, .02, 5},
      {Resin, {Crude}, 2, .03, 1},
      {Fuel, {Crude}, 2, .04, 3},
      {Plastic, {Resin}, 1, .02, 1},
      {Rubber, {Resin}, 1, .02, 3},
      {Devices, {Plastic, Chips}, 2, .03, 5},
      {Consumer, {Plastic}, 1, .02, 6},
      {Food, {Crop}, 1, .05, 2},
      {Cold, {Food}, 2, .02, 2},
      {Shops, {Cold, Packaging}, 1, .01, 3},
      {Pulp, {Timber}, 2, .08, 2},
      {Paper, {Pulp}, 1, .06, 2},
      {Packaging, {Paper}, 1, .02, 2},
      {Robots, {Chips, Machinery}, 3, .03, 5},
      {Appliances, {Chips}, 1, .01, 4},
      {Computers, {Chips}, 2, .02, 3},
      {Equipment, {Machinery}, 2, .03, 5},
      {Spares, {Machinery}, 1, .02, 4}};
  return data;
}
Id Bin::held() const {
  return Id(available) + reserved + inProgress + inTransit + awaiting +
         finished;
}
SupplyChain::SupplyChain() {
  for (unsigned i = 0; i < stock.size(); i++)
    stock[i].available = economy::commodity(Good(i)).initial;
}
bool SupplyChain::conserved() const {
  using Wide = UInt128;
  Wide made = 0, used = 0;
  std::set<Id> ids;
  std::array<Bin, economy::goods> expected{};
  for (auto &r : recipes()) {
    auto &w = work[unsigned(r.product)];
    if ((w.phase == BatchPhase::Processing) != (w.remaining != 0) ||
        w.remaining > r.duration)
      return false;
    for (auto g : r.inputs) {
      auto &x = expected[unsigned(g)];
      x.reserved += w.phase == BatchPhase::Reserved;
      x.inProgress += w.phase == BatchPhase::Processing;
      x.awaiting += w.phase == BatchPhase::Inspection;
    }
  }
  for (unsigned i = 0; i < stock.size(); i++) {
    auto &b = stock[i];
    auto &e = expected[i];
    auto &t = route.trucks[i];
    auto &spec = economy::commodity(Good(i));
    if (b.held() > spec.storage ||
        Wide(spec.initial) + b.imported + b.produced !=
            Wide(b.held()) + b.consumed + b.delivered + b.scrap ||
        Id(b.inTransit) != Id(t.lots) + (i == unsigned(Ore) ? rail.load : 0) ||
        b.reserved != e.reserved || b.inProgress != e.inProgress ||
        b.awaiting != e.awaiting)
      return false;
    if (t.id) {
      if (!ids.insert(t.id).second || t.id >= route.next || !t.lots || !t.eta ||
          t.eta > 2 || t.price <= 0)
        return false;
    } else if (t != economy::Contract{})
      return false;
    made += b.produced;
    used += b.consumed;
  }
  return rail.received <= rail.manifest &&
         rail.manifest - rail.received == unsigned(rail.load > 0) &&
         rail.load <= 16 &&
         Wide(rail.delivered) + rail.load <= bin(Ore).imported &&
         made == used && pendingOre <= playerOre &&
         playerOre - pendingOre <= bin(Ore).imported && route.next;
}
void SupplyChain::deliverCart() {
  if (playerOre == UINT64_MAX)
    throw std::overflow_error("ore tally");
  ++playerOre;
  ++pendingOre;
}
bool SupplyChain::issue(Good good) {
  auto &b = stock[unsigned(good)];
  if (!b.available)
    return false;
  --b.available;
  ++b.delivered;
  return true;
}
Delivery SupplyChain::deliverSteel(Line &line, const city::Plant &plant) {
  auto &steel = stock[unsigned(Steel)];
  if (!steel.available)
    return Delivery::OutOfStock;
  auto result = line.act(Action::Deliver, plant);
  if (result == Result::Blocked)
    return Delivery::Blocked;
  if (result != Result::Changed)
    throw std::logic_error("steel delivery requires a production occupation");
  --steel.available;
  ++steel.delivered;
  return Delivery::Received;
}
double SupplyChain::load() const {
  double loadMW = 0;
  for (auto &r : recipes())
    if (work[unsigned(r.product)].phase == BatchPhase::Processing)
      loadMW += r.mw;
  return loadMW;
}
void SupplyChain::advance(unsigned intervals, const energy::Allocation &power) {
  // A distant region runs the identical fixed steps, including freight ETAs.
  while (intervals--) {
    if (ticks == UINT64_MAX)
      throw std::overflow_error("regional clock");
    ++ticks;
    if (!(power.reasons &
          (bit(PauseReason::Freight) | bit(PauseReason::Shutdown)))) {
      for (unsigned i = 0; i < stock.size(); i++) {
        auto g = Good(i);
        auto &b = stock[i];
        auto &spec = economy::commodity(g);
        if (route.trucks[i].id) {
          auto n = route.unload(g);
          b.inTransit -= n;
          b.available += n;
        }
        auto demand = spec.demand * market.demandBP / 10000;
        if (g == Spares && b.available <= 4)
          demand = 0;
        auto sales = std::min(b.available, demand);
        b.available -= sales;
        b.delivered += sales;
        // Reserve inbound room for the scale truck ahead of regional ore.
        if (g == Ore && pendingOre && b.held() < spec.storage) {
          ++b.finished;
          ++b.imported;
          --pendingOre;
        }
        // A seized pump stops machinery. Reserve an emergency order
        // through the external portal if the last spare has been issued.
        const bool emergency = g == Spares && !b.held() &&
                               (power.reasons & bit(PauseReason::Fault));
        if ((g <= Chips || emergency) && (g == Ore ? mineOpen : route.portal) &&
            b.held() < spec.initial) {
          auto n = unsigned(spec.initial - b.held());
          b.finished += n;
          b.imported += n;
        }
        if (b.finished && !route.trucks[i].id) {
          route.dispatch(g, b.finished, market.price(g, b.available));
          b.inTransit += b.finished;
          b.finished = 0;
        }
      }
    }
    // Round-robin priority prevents a small upstream batch starving a branch.
    double water = power.water > 0 ? 1 : 0;
    auto &list = recipes();
    for (unsigned k = 0; k < list.size(); k++) {
      auto &r = list[(ticks + k) % list.size()];
      auto i = unsigned(r.product);
      auto &w = work[i];
      auto &out = stock[i];
      w.blockage = power.reasons & ~bit(PauseReason::Fault);
      if (r.product == Machinery || r.product == Cars)
        w.blockage |= power.reasons & bit(PauseReason::Fault);
      if (water < r.waterFraction)
        w.blockage |= bit(PauseReason::Water);
      if (out.held() + r.inputs.size() > economy::commodity(r.product).storage)
        w.blockage |= bit(PauseReason::Full);
      if (w.phase == BatchPhase::Idle)
        for (auto g : r.inputs)
          if (!bin(g).available)
            w.blockage |= bit(PauseReason::Stockout);
      if (w.blockage)
        continue;
      water -= r.waterFraction;
      for (auto g : r.inputs) {
        auto &in = stock[unsigned(g)];
        switch (w.phase) {
        case BatchPhase::Idle:
          --in.available;
          ++in.reserved;
          break;
        case BatchPhase::Reserved:
          --in.reserved;
          ++in.inProgress;
          break;
        case BatchPhase::Processing:
          if (w.remaining == 1) {
            --in.inProgress;
            ++in.awaiting;
          }
          break;
        case BatchPhase::Inspection:
          --in.awaiting;
          ++in.consumed;
          ++out.finished;
          ++out.produced;
          break;
        }
      }
      switch (w.phase) {
      case BatchPhase::Idle:
        w.phase = BatchPhase::Reserved;
        break;
      case BatchPhase::Reserved:
        w.phase = BatchPhase::Processing;
        w.remaining = r.duration;
        break;
      case BatchPhase::Processing:
        if (!--w.remaining)
          w.phase = BatchPhase::Inspection;
        break;
      case BatchPhase::Inspection:
        w.phase = BatchPhase::Idle;
        break;
      }
    }
    assert(conserved());
  }
}
} // namespace omg::industry
