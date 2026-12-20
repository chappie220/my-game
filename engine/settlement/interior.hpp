#pragma once

#include "engine/settlement/envelope.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace omg::city::home {
// Metres in the building's right-handed frame. Origin at the left front
// exterior corner at finished floor level. +X along the street, +Y in, +Z up.
using Vec = glm::dvec3;
inline constexpr double partitionThickness = .14;
struct Box {
  Vec lo{}, hi{};
  Vec center() const { return (lo + hi) * .5; }
  Vec size() const { return hi - lo; }
  Box translated(Vec d) const { return {lo + d, hi + d}; }
  bool operator==(const Box &) const = default;
};
enum class Purpose {
  Hall,
  Living,
  Kitchen,
  Bedroom,
  Study,
  Bath,
  Shop,
  Office,
  Workshop,
  Warehouse,
  Reception,
  Reading
};
struct Room {
  Id id{};
  unsigned floor{};
  Purpose purpose{};
  Box clear; // excludes walls, includes any stair in a hall
  bool operator==(const Room &) const = default;
};
struct Door {
  Id id{}, from{}, to{}; // 0 = outdoors. Interior doors run from hall to room.
  Box closed; // rough opening in width/height, depth of the closed slab
  Point hinge{}; // fixed vertical pin in building coordinates
  double sweep{std::numbers::pi / 2.}; // signed radians, +CCW

  // The entrance has two fixed sidelights and a transom. The passage
  // between them is the only part that moves or exchanges outdoor air.
  Box passage() const {
    auto b = closed;
    if (!from) {
      auto width = closed.size().x >= 2. ? 1.50 : std::min(1.01, closed.size().x);
      b.lo.x = closed.center().x - width * .5;
      b.hi.x = b.lo.x + width;
      b.hi.z = b.lo.z + std::min(2.17, closed.size().z);
    }
    return b;
  }
  Box panel() const {
    auto b = passage();
    b.lo[from ? 1 : 0] += .006;
    b.hi[from ? 1 : 0] -= .006;
    b.lo.z += .012;
    b.hi.z -= .006;
    return b;
  }
  Vec bellPosition() const { return {closed.lo.x - .33, -.085, closed.lo.z + 1.309}; }
  static constexpr double viewerHeight = 1.563;
  bool hasViewer(Use use) const {
    return !from && (use == Use::House || use == Use::Apartment);
  }
  Vec eyepiece() const {
    return {closed.center().x, closed.hi.y + .010, closed.lo.z + viewerHeight};
  }
  Vec spindle() const {
    auto b = panel();
    auto c = b.center();
    unsigned axis = from ? 1 : 0;
    c[axis] = hinge[axis] < c[axis] ? b.hi[axis] - .081 : b.lo[axis] + .081;
    c.z = closed.lo.z + 1.025;
    return c;
  }
  Vec cylinder() const { return spindle() - Vec(0., 0., .114); }
  std::array<Box, 2> bodies() const {
    auto b = panel();
    unsigned axis = from ? 1 : 0;
    auto center = spindle();
    center[axis] += hinge[axis] < center[axis] ? -.051 : .051;
    auto half = b.size() * .5;
    half[axis] = .083;
    half[1 - axis] += .066;
    half.z = .061;
    return {b, Box{center - half, center + half}};
  }
  // Normalised traversal time includes latch release before rotation.
  // Interactions, visibility, airflow and continuous collision share it.
  static double ease(double u) {
    u = std::clamp(u, 0., 1.);
    return u * u * (3. - 2. * u);
  }
  double angle(double progress) const {
    return sweep * ease((progress - released) / (1. - released));
  }
  static constexpr double released = .115;
  static constexpr unsigned full = 90, notch = 10;
  static double travel(unsigned degrees) {
    if (!degrees || degrees >= full)
      return degrees ? 1. : 0.;
    // Invert the cubic opening curve. A wheel notch covers the same
    // physical angle near the strike as it does near the stop.
    double phase = .5 + std::sin(std::asin(2. * degrees / full - 1.) / 3.);
    return released + (1. - released) * phase;
  }
  static double depression(double progress) {
    return ease(progress / .105) * (1. - ease((progress - .155) / .138));
  }
  Point rotate(Point p, double progress) const {
    auto a = angle(progress);
    auto v = p - hinge;
    return hinge + std::cos(a) * v + std::sin(a) * Point{-v.y, v.x};
  }
  bool operator==(const Door &) const = default;
};
struct Window {
  Id id{}, room{};
  unsigned wall{}; // 0 = front, 1 = right, 2 = rear, 3 = left
  Box opening;     // clipped to room, includes full wall thickness
  bool operable{};
  bool operator==(const Window &) const = default;
};
struct Stair {
  Id lower{}, upper{}; // hall IDs. Right flight rises +Y, left returns -Y.
  Box well;         // from lower to upper floor surface; includes rear landing
  double landing{}; // local Y where the landing starts
  unsigned count{}; // risers in EACH flight
  bool operator==(const Stair &) const = default;
};
struct Level {
  Id id{};
  Box inside; // clear of exterior walls, slab and ceiling
  std::size_t firstPartition{}, endPartition{}; // half-open indices in barriers
  std::optional<Box> court; // Open-air void in local coordinates, excluding its guard.
  bool operator==(const Level &) const = default;
};
struct Plan {
  Id building{};
  Vec origin{}; // survey coordinates
  Point x{1, 0}, y{0, 1};
  double thickness{};
  bool powered{};
  std::vector<Level> levels;
  std::vector<Room> rooms;
  std::vector<Door> doors; // entrance first
  std::vector<Window> windows;
  std::vector<Stair> stairs;
  // Static blockers, including walls across window openings and railings.
  // Walkable boxes represent full slabs, entrance steps, treads and landings.
  std::vector<Box> barriers, surfaces;
  unsigned storefront{}; // Index into the Planet retail schedule, shared by fascia and fitout.
  bool planetary{};
  Use use{};
  std::optional<Box> lift; // Enclosed shaft through all levels, landing doors stay closed.
  Vec world(Vec p) const { return origin + Vec(x * p.x + y * p.y, p.z); }
  Vec local(Vec p) const {
    auto d = p - origin;
    return {glm::dot(Point(d), x), glm::dot(Point(d), y), d.z};
  }
  bool operator==(const Plan &) const = default;
};
// Threshold rise is measured above the approach pavement. A surveyed
// Planet lot must produce a complete plan or report a generation error.
std::optional<Plan> layout(const Envelope &, double thresholdRise);
inline constexpr double approachLift = .078;
std::optional<Plan> layout(const Building &, const Utilities &, const Survey &);
Id roomAt(const Plan &, Vec feet);
} // namespace omg::city::home
