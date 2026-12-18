#include "engine/economy/contracts.hpp"
namespace omg::economy {
unsigned offerBP(const Market &market, Good g, unsigned stock) {
  // Base tariff within the ordinary demand band.
  if (market.demandBP == 10000)
    return 10000;
  return unsigned(10000 * market.price(g, stock) / commodity(g).cents);
}
} // namespace omg::economy
