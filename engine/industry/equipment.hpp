#pragma once
#include "engine/industry/line.hpp"
namespace omg::industry {
enum class Machine {
  Press,
  Coil,
  Welding,
  Transfer,
  Lift,
  Station,
  Carrier,
  Rack,
  Forklift,
  Lathe,
  Mill,
  Gauge,
  Vessel,
  Packing,
  Refrigeration,
  Compressor,
  Transformer,
  Cabinet,
  Desks,
  Lockers,
  Canteen,
  Container,
  StockBars,
  Crane,
  Pallet,
  Tote
};
enum class Operation {
  Stopped,
  Idle,
  Running,
  Starved,
  Paused,
  Fault,
  Maintenance
};
struct Specification {
  V size, inlet, outlet;
  double service;
};
Specification specification(Machine);
Operation operation(const Line &);
} // namespace omg::industry
