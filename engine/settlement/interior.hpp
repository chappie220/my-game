#pragma once

#include "engine/settlement/envelope.hpp"

namespace omg::city::home {
// Metres in the building's right-handed frame. Origin at the left front
// exterior corner at finished floor level. +X along the street, +Y in, +Z up.
using Vec = glm::dvec3;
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
  Office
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
  Box closed;
  Point slide{}; // translation when fully open
  Box leaf(double fraction) const {
    return closed.translated(Vec(slide * fraction, 0.));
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
  Vec world(Vec p) const { return origin + Vec(x * p.x + y * p.y, p.z); }
  Vec local(Vec p) const {
    auto d = p - origin;
    return {glm::dot(Point(d), x), glm::dot(Point(d), y), d.z};
  }
  bool operator==(const Plan &) const = default;
};
// Threshold rise is measured above the approach pavement. Sites without a
// viable stair core or with an unsupported program keep their closed shell.
std::optional<Plan> layout(const Envelope &, double thresholdRise);
inline constexpr double approachLift = .078;
std::optional<Plan> layout(const Building &, const Utilities &, const Survey &);
Id roomAt(const Plan &, Vec feet);
} // namespace omg::city::home
