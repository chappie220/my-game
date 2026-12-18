#pragma once
#include "engine/economy/contracts.hpp"
namespace omg::economy {
struct TradeRoute {
  Id next{1};
  std::array<Contract, goods> trucks{};
  bool portal{true};
  void dispatch(Good, unsigned, Cents);
  unsigned unload(Good);
  bool operator==(const TradeRoute &) const = default;
};
} // namespace omg::economy
