#pragma once
#include "engine/planet/coordinates.hpp"
#include "engine/transport/intercity.hpp"
#include <map>
#include <numbers>
namespace omg::transport {
enum class AirportClass { Local, Regional, Hub };
struct Airport {
  Id id, population;
  AirportClass size;
  double runway;
  unsigned stands;
  static Airport plan(Id key, Id population, unsigned passengers);
  // Coordinates in metres relative to the parked aircraft.
  std::optional<double> floor(Point p, bool cleared, bool docked) const;
};
enum class FlightPhase {
  Gate,
  Pushback,
  TaxiOut,
  Roll,
  Climb,
  Cruise,
  Descent,
  Approach,
  Touchdown,
  TaxiIn,
  Arrived
};
struct FlightPose {
  FlightPhase phase;
  Frame body;
  double distance, altitude, speed, gear;
};
struct AirRoute {
  planet::Definition world;
  V source, forward, pole;
  Id id, aircraft;
  Airport harbor, alpine;
  double length, ocean;
  std::vector<V> skyline;
  static constexpr double fieldY = 1850., runwayY = 340., floorZ = 3.58,
                          altitude = 10800.;
  static constexpr unsigned lineup = 180 * 60, liftoff = lineup + 36 * 60,
                            climb = 900 * 60;
  unsigned cruise{}, landing{}, duration{};
  AirRoute(planet::Definition, V origin, Id city, Id population);
  Frame field(bool overseas) const;
  V up(double distance, double lateral = 0) const;
  V globe(V chart) const;
  // Orbit hour zero is the prime meridian's solar noon.
  double hour(Id ticks) const {
    return 19.17 - planet::angles(source).y * 12 / std::numbers::pi +
           ticks / 216000.;
  }
  FlightPose pose(Id tick, bool returning) const;
  static Frame bus(Id tick);
  Frame alpineBus(Id tick) const;
  static bool busOpen(Id tick);
  static unsigned lod(double height);
  static economy::Cents fare(double meters, unsigned seats);
};
struct SkyStream {
  struct Page {
    planet::Tile tile;
    planet::Surface ground;
    V center;
  };
  std::map<int, Page> pages;
  std::vector<int> priorities;
  bool prepare(const AirRoute &, const FlightPose &, bool returning,
               unsigned budget);
  static constexpr int pitch = 16000;
};
struct Pilot {
  Id assignment{};
  bool relief{};
  unsigned checks{}, penalty{};
  bool operator==(const Pilot &) const = default;
  void claim(employment::Employment &, const AirRoute &, Id);
  void handOver(employment::Employment &);
  void confirm(const FlightPose &);
  unsigned settle(employment::Employment &, Id);
};
struct Flight {
  Id tick{}, leg{1};
  bool running{};
  Pilot pilot;
  bool returning() const { return !(leg % 2); }
  void advance(const AirRoute &, bool ready);
  bool operator==(const Flight &) const = default;
};
} // namespace omg::transport
