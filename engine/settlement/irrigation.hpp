#pragma once
#include "engine/settlement/fields.hpp"

namespace omg::city {
enum class WaterPoint { Well, Intake, Reservoir, Pump, Gate, Margin, Drain };
enum class WaterLink { Supply, Pipe, Canal, Drainage };
struct IrrigationNode {
  Id id{}, farm{}, field{};
  Point p;
  WaterPoint kind{};
  double elevation{}, storage{}; // m, L of balancing storage
};
struct IrrigationLink {
  Id id{};
  unsigned from{}, to{}; // node indices
  WaterLink kind{};
  double capacity{}, flow{}; // L/day
};
struct Irrigation {
  double delivered{}, capacity{}, demand{}, drainage{}; // L/day
  std::vector<IrrigationNode> nodes;
  std::vector<IrrigationLink> links;
};
// Assign farm IDs, serve whole daily demands and mark unserved plots fallow.
// The input vector order is preserved. The survey budget is in L/day.
Irrigation irrigate(const Layout &, const Grid &, std::vector<Field> &,
                    double supply);
} // namespace omg::city
