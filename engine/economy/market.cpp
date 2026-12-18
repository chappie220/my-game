#include "engine/economy/market.hpp"
namespace omg::economy {
const Commodity &commodity(Good good) {
  // One unit is a tonne-equivalent consignment, including packaging.
  static constexpr Commodity all[]{{"Iron ore", 64, 12, 9500, 0},
                                   {"Coal", 48, 12, 7000, 0},
                                   {"Limestone", 40, 8, 2600, 0},
                                   {"Crude", 48, 9, 15000, 0},
                                   {"Grain", 40, 6, 6000, 0},
                                   {"Timber", 48, 8, 6400, 0},
                                   {"Components", 80, 18, 19000, 0},
                                   {"Steel", 72, 18, 29000, 0},
                                   {"Machinery", 48, 6, 61000, 0},
                                   {"Automotive", 48, 0, 143000, 8},
                                   {"Shipbuilding", 36, 0, 130000, 4},
                                   {"Cement", 48, 6, 6100, 0},
                                   {"Construction", 40, 0, 48000, 3},
                                   {"Feedstock", 56, 16, 19000, 0},
                                   {"Transport fuel", 40, 8, 25000, 2},
                                   {"Plastic", 48, 12, 26000, 0},
                                   {"Rubber", 48, 6, 23000, 0},
                                   {"Electronics", 48, 0, 52000, 3},
                                   {"Consumer", 48, 0, 27000, 3},
                                   {"Food", 48, 5, 12000, 0},
                                   {"Cold freight", 48, 3, 17000, 0},
                                   {"Retail", 48, 0, 22000, 3},
                                   {"Pulp", 36, 4, 8100, 0},
                                   {"Paper", 36, 5, 9100, 0},
                                   {"Packaging", 48, 5, 10000, 1},
                                   {"Industrial robots", 48, 0, 153000, 4},
                                   {"Appliances", 36, 0, 78000, 3},
                                   {"Computing", 36, 0, 134000, 3},
                                   {"Capital equipment", 48, 0, 74000, 2},
                                   {"Maintenance spares", 40, 6, 32000, 1}};
  static_assert(std::size(all) == goods);
  return all[unsigned(good)];
}
Cents Market::price(Good g, unsigned inventory) const {
  auto &c = commodity(g);
  return c.cents * (demandBP + 3000 * (c.storage - inventory) / c.storage) /
         10000;
}
} // namespace omg::economy
