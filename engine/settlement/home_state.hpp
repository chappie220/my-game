#pragma once
#include "engine/settlement/interior.hpp"

namespace omg::city::home {
// Vectors parallel the canonical Plan. On disk use stable IDs and reject
// records that no longer match the generated plan.
struct State {
  std::vector<env::Room> air;
  std::vector<double> doors; // actuator progress [0,1] including latch
  std::vector<unsigned> targetDegrees; // requested openings in 10 degree steps
  std::vector<bool> windows, lights;   // one per window and room respectively
  // One thumbturn on the hall side of the main entrance. The mortise
  // remains engaged until the bolt has fully retracted.
  bool boltTarget{};
  double deadbolt{};
  bool locked() const { return boltTarget || deadbolt != 0.; }
  bool validBolt(const Plan &p) const {
    return !locked() ||
           (deadbolt >= 0. && deadbolt <= 1. && !p.doors.empty() &&
            !p.doors.front().from && !doors.empty() && doors.front() == 0. &&
            !targetDegrees.empty() && targetDegrees.front() == 0);
  }
  bool operator==(const State &) const = default;
};
bool initiallyOpen(const Plan &, const Door &);
State initial(const Plan &, env::Outdoor);
void ventilate(const Plan &, State &, env::Outdoor, double seconds,
               Id occupant);
} // namespace omg::city::home
