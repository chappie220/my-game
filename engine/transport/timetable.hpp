#pragma once
#include "engine/transport/bus.hpp"
namespace omg::transport {
enum class Service { B1, B2, B3, Metro, Freight, HighSpeed };
struct Node {
  Id id;
  std::string_view name;
  Point platform;
  unsigned demand;
};
struct Edge {
  Id from, to;
  double length;
  unsigned ticks;
};
struct Line {
  Id id;
  Service kind;
  unsigned capacity, fareCents, fleet;
  std::vector<Node> stops;
  std::vector<Edge> edges;
  unsigned period{}, dwell{660}, epoch{};
  Id elapsed(Id tick, unsigned vehicle) const;
  void schedule(double speed);
};
struct Trip {
  unsigned leg;
  Id run;
  double fraction, door;
  unsigned load, until;
  bool boarding() const { return door == 1.; }
};
inline constexpr unsigned dwellTicks = 660;
Trip service(const Line &, Id tick, unsigned vehicle = 0);
unsigned nextArrival(const Line &, Id tick, unsigned stop);
} // namespace omg::transport
