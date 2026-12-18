#pragma once
#include "engine/economy/piecework.hpp"
#include <array>
#include <string_view>
namespace omg::economy {
enum class Good {
  Ore,
  Coal,
  Limestone,
  Crude,
  Crop,
  Timber,
  Chips,
  Steel,
  Machinery,
  Cars,
  Ships,
  Cement,
  Building,
  Resin,
  Fuel,
  Plastic,
  Rubber,
  Devices,
  Consumer,
  Food,
  Cold,
  Shops,
  Pulp,
  Paper,
  Packaging,
  Robots,
  Appliances,
  Computers,
  Equipment,
  Spares,
  Count
};
inline constexpr unsigned goods = unsigned(Good::Count);
struct Commodity {
  std::string_view name;
  unsigned storage, initial;
  Cents cents;
  unsigned demand;
};
const Commodity &commodity(Good);
struct Market {
  unsigned demandBP{10000};
  Cents price(Good, unsigned inventory) const;
  bool operator==(const Market &) const = default;
};
} // namespace omg::economy
