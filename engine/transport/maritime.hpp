#pragma once
#include "engine/transport/aviation.hpp"
namespace omg::transport {
struct Seaway {
  static constexpr double level = -2.4, shore = 768, island = 1768, berth = 72;
  static constexpr Id dwell = 1350, sail = 7800, leg = dwell + sail;
  static double height(Point p, double time);
  static Frame ferry(Id clock);
  static bool open(Id tick) { return tick % leg < dwell; }
  static double spur(double x);
  static std::optional<double> pier(Point p);
};
struct Shipping {
  Id bill{}, received{}, elapsed{}, delivered{};
  unsigned tons{};
  bool operator==(const Shipping &) const = default;
  bool load(Cargo &);
  bool unload(const AirRoute &, Id);
  Frame pose(const AirRoute &, Id clock) const;
  static constexpr Id handling = 3600;
  static Id span(const AirRoute &route) { return duration(route) + handling; }
  static Id duration(const AirRoute &route) {
    return Id(route.length / 12. * 60);
  }
  void advance(const AirRoute &, Id steps, bool blocked);
  double distance(const AirRoute &) const;
};
enum class Carrier { Foot, Bus, Aircraft, Ferry, AlpineBus };
enum class Pass { None, Checked, Boarding };
struct Voyage {
  Flight flight;
  Shipping ship;
  Carrier mode{};
  Pass pass{};
  Id vehicle{};
  V local{};
  bool seated{}, cockpit{};
  bool onBus() const {
    return mode == Carrier::Bus || mode == Carrier::AlpineBus;
  }
  bool aboard() const { return mode != Carrier::Foot; }
  bool operator==(const Voyage &) const = default;
  Frame frame(const AirRoute &, Id tick) const;
  Id identity(const AirRoute &) const;
  bool clear(Point) const;
};
} // namespace omg::transport
