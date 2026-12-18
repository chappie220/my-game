#pragma once
#include <compare>
#include <cstdint>
#include <map>
namespace omg::economy {
using Cents = std::int64_t;
using Id = std::uint64_t;
struct Quote {
  Cents base{};
  unsigned difficulty{10000}, skill{10000};
  bool operator==(const Quote &) const = default;
};
Cents piecework(Quote, unsigned quality);
struct Key {
  Id player, task, unit;
  auto operator<=>(const Key &) const = default;
};
struct Receipt {
  Cents credit{}, debit{};
  bool reversed{};
  bool operator==(const Receipt &) const = default;
};
class Ledger {
  std::map<Key, Receipt> payments_;
  Cents player_{}, employer_{};

public:
  const auto &entries() const { return payments_; }
  Cents wallet() const { return player_; }
  Cents payroll() const { return employer_; }
  const Receipt &post(Key, Cents);
  const Receipt &reverse(Key);
  bool operator==(const Ledger &) const = default;
};
} // namespace omg::economy
