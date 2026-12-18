#pragma once
#include "engine/economy/trade.hpp"
#include "engine/energy/distribution.hpp"
#include "engine/industry/line.hpp"
#include "engine/transport/railway.hpp"
#include <vector>
namespace omg::industry {
using economy::Good;
using economy::Id;
struct Recipe {
  Good product;
  std::vector<Good> inputs;
  double mw, waterFraction;
  unsigned duration;
};
const std::vector<Recipe> &recipes();
struct Bin {
  unsigned available{}, reserved{}, inProgress{}, inTransit{}, awaiting{},
      finished{};
  Id delivered{}, scrap{}, imported{}, produced{}, consumed{};
  Id held() const;
  bool operator==(const Bin &) const = default;
};
enum class BatchPhase { Idle, Reserved, Processing, Inspection };
struct Batch {
  BatchPhase phase{};
  unsigned remaining{};
  unsigned blockage{};
  bool operator==(const Batch &) const = default;
};
enum class Delivery { Received, OutOfStock, Blocked };
struct SupplyChain {
  std::array<Bin, economy::goods> stock{};
  std::array<Batch, economy::goods> work{};
  economy::TradeRoute route;
  economy::Market market;
  transport::Railway rail;
  bool mineOpen{true};
  Id ticks{}, playerOre{}, pendingOre{};
  SupplyChain();
  const Bin &bin(Good g) const { return stock[unsigned(g)]; }
  bool conserved() const;
  void deliverCart();
  bool issue(Good);
  Delivery deliverSteel(Line &, const city::Plant &);
  double load() const;
  void advance(unsigned intervals, const energy::Allocation &);
  bool operator==(const SupplyChain &) const = default;
};
} // namespace omg::industry
