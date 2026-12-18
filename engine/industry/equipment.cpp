#include "engine/industry/equipment.hpp"
namespace omg::industry {
Specification specification(Machine kind) {
  using enum Machine;
  auto equipment = [](double x, double y, double z, double clearance = .55) {
    return Specification{
        {x, y, z}, {-x / 2, 0, .85}, {x / 2, 0, .85}, clearance};
  };
  switch (kind) {
  case Press:
    return equipment(5.6, 4, 6.9, 1.);
  case Coil:
    return equipment(3.4, 3, 2.9);
  case Welding:
    return equipment(6.8, 5.8, 3.8, 1.);
  case Transfer:
    return equipment(5, 2, 1.2);
  case Lift:
    return equipment(5.6, 3.7, 4.);
  case Station:
    return equipment(2., 1.1, 2.4);
  case Carrier:
    return equipment(6, 4, 5.2);
  case Rack:
    return equipment(2, 12, 7.6, .8);
  case Forklift:
    return equipment(2, 4.5, 3.);
  case Lathe:
    return equipment(4., 2.1, 2.15);
  case Mill:
    return equipment(4., 3.1, 3.1);
  case Gauge:
    return equipment(2.6, 1.65, 2.2);
  case Vessel:
    return equipment(3., 3., 5.1);
  case Packing:
    return equipment(6, 2.3, 2.7);
  case Refrigeration:
    return equipment(4., 2, 2.6);
  case Compressor:
    return equipment(3., 1.8, 2.1);
  case Transformer:
    return equipment(4.3, 3.2, 4.1);
  case Cabinet:
    return equipment(3.5, 1, 2.3);
  case Desks:
    return equipment(4, 2, 1.7);
  case Lockers:
    return equipment(4., 1, 2.2);
  case Canteen:
    return equipment(3., 2.7, 1.3);
  case Container:
    return equipment(6.1, 2.5, 2.65);
  case StockBars:
    return equipment(5.2, 1.8, 2.3);
  case Crane:
    return equipment(12, 1.4, 2.);
  case Pallet:
    return equipment(1.2, .8, .8);
  case Tote:
    return equipment(1.2, .8, .8);
  }
  throw std::logic_error("unknown industrial equipment");
}
Operation operation(const Line &line) {
  using enum Operation;
  auto &t = line.jobs.task;
  if (line.service.shutdown ||
      (line.service.regional & bit(PauseReason::Shutdown)))
    return Stopped;
  if (line.service.fault || (line.service.regional & bit(PauseReason::Fault)))
    return Fault;
  if (t.pauses & bit(PauseReason::Manual))
    return Maintenance;
  if (t.pauses & bit(PauseReason::Stockout))
    return Starved;
  if (t.pauses || line.service.regional)
    return Paused;
  return t.stage == Stage::Running ? Running : Idle;
}
} // namespace omg::industry
