#include "engine/economy/trade.hpp"
#include <cassert>
#include <stdexcept>
namespace omg::economy {
void TradeRoute::dispatch(Good g, unsigned lots, Cents price) {
  auto &t = trucks[unsigned(g)];
  assert(!t.id && lots && price > 0);
  if (next == UINT64_MAX)
    throw std::overflow_error("freight sequence");
  t = {next++, lots, 2, price};
}
unsigned TradeRoute::unload(Good g) {
  auto &t = trucks[unsigned(g)];
  assert(t.id && t.eta);
  if (--t.eta)
    return 0;
  auto lots = t.lots;
  t = {};
  return lots;
}
} // namespace omg::economy
