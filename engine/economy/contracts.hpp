#pragma once
#include "engine/economy/market.hpp"
namespace omg::economy {
struct Contract {
  Id id{};
  unsigned lots{}, eta{};
  Cents price{};
  bool operator==(const Contract &) const = default;
};
unsigned offerBP(const Market &, Good, unsigned stock);
} // namespace omg::economy
