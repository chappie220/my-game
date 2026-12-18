#pragma once
#include "engine/employment/tasks.hpp"
#include "engine/energy/grid.hpp"
namespace omg::energy {
struct Controls {
  bool brownout{}, pumpFault{}, waterCut{}, sewerCut{}, noTreatment{},
      wasteFull{}, freightCut{}, shutdown{};
  bool operator==(const Controls &) const = default;
};
struct Allocation {
  Grid::Balance balance;
  Generator solar, gas;
  double powerKW, water, drain, treated, recycled;
  unsigned reasons;
};
struct Distribution {
  Grid grid;
  city::Id solarBus, gasBus;
  double regionalLoad;
  static Distribution connect(const city::Utilities &, const city::Plant &);
  Allocation run(const city::Plant &, Controls, double processMW) const;
};
} // namespace omg::energy
