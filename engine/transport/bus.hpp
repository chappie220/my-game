#pragma once
#include "engine/settlement/stream.hpp"
#include <glm/glm.hpp>
namespace omg::transport {
using city::Id;
using city::Point;
using V = glm::dvec3;
struct Frame {
  V origin;
  glm::dmat3 axes;
  V world(V p) const { return origin + axes * p; }
  V local(V p) const { return glm::transpose(axes) * (p - origin); }
};
inline constexpr double halfLength = 4.2, halfWidth = 1.225, doorX = 3.0,
                        floorZ = .34;
struct Stop {
  Id id, edge;
  unsigned start, end;
  Point center, forward, platform;
  double distance;
};
struct Sample {
  double station;
  V p;
};
struct Route {
  Id id, vehicle;
  std::array<Stop, 2> stops;
  std::array<std::vector<Sample>, 2> legs;
  std::array<std::vector<Id>, 2> edges;
  Frame pose(unsigned leg, double distance) const;
  bool fits(const city::Graph &) const;
};
std::optional<Stop> stop(const city::Snapshot &, const city::Building &,
                         Id parent);
std::optional<Route> connect(const city::Snapshot &, Stop, Stop);
enum class Motion { Opening, Dwell, Closing, Departing, Cruise, Braking };
enum class Access { Ready, Moving, Closed, WrongStop, TooFar, Blocked };
struct Bus {
  unsigned leg{}, ticks{};
  Motion motion{Motion::Opening};
  double distance{}, speed{};
  double door() const;
  Access access(unsigned stop, double gap, bool blocked) const;
  void step(const Route &, bool blocked);
  double eta(const Route &, unsigned stop) const;
  bool operator==(const Bus &) const = default;
};
inline constexpr std::array<double, 2> axles{-2.55, 1.66};
inline constexpr double tyreRadius = .435, halfDoor = .59, foldAngle = 1.414;
// Half opening after both leaves fold, less the seals and walking radius.
inline constexpr double doorClearance = .25;
inline constexpr double minimumRadius = 5.4;
inline constexpr std::array<double, 5> seatRows{.73, -.035, -.80, -1.565,
                                                -3.48};
inline constexpr unsigned sitDuration = 24;
struct Passenger {
  V local{};
  bool seated{};
  unsigned sitting{};
  V aisle{};
  void adjustSeat();
  V seat() const;
  bool operator==(const Passenger &) const = default;
};
bool cabinClear(Point);
} // namespace omg::transport
