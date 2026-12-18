#pragma once
#include "engine/energy/generation.hpp"
#include <span>
namespace omg::energy {
enum class State { Normal, Brownout, Blackout };
enum class Cause {
  None,
  Generation,
  Transmission,
  Substation,
  Fault,
  Maintenance
};
struct Grid {
  city::Id transmission, substation, terminal;
  double hvMW, feederMW;
  struct Balance {
    double city, transit, campus, generated, shortage;
    State state;
    Cause cause;
  };
  Balance run(std::span<Generator>, double cityMW, double transitMW,
              double factoryMW) const;
};
} // namespace omg::energy
