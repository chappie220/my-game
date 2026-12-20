#pragma once
#include "engine/settlement/furnishing.hpp"
#include <optional>

namespace omg::city::home {
struct LightFixture {
  Id room;
  Vec bulb;
  double radius, intensity;
};
struct Sash {
  Id window;
  Mesh rim, glass;
  Vec travel;
};
struct Shell {
  Mesh structure, fittings, panes, ceiling, bell;
  std::vector<Sash> sliders;
  std::vector<LightFixture> lamps;
  std::optional<Vec> sconce;
};
inline constexpr double bellTravel = .006;
namespace craft {
struct Maker;
constexpr Point plaqueSize(unsigned digits, double pitch) {
  return {(digits + .84) * pitch, 2.18 * pitch};
}
void plaque(const Maker &, Id number, unsigned digits, double pitch);
void intercom(Shell &, Vec button, bool powered);
} // namespace craft

inline Vec porchBulb(const Plan &p) {
  const auto &cut = p.doors.front().closed;
  return {cut.center().x, -.554, cut.hi.z + .113};
}
Shell buildShell(const Plan &, const Building &, unsigned floor);
// A single survey-space draw. Use the same openings, steps and hinged
// entrance as the walkable storeys, without constructing any furnishings.
struct State;
struct StreetState {
  double progress{};
  std::vector<bool> lights, windows; // Empty for an unvisited building
  bool matches(const State *) const;
  bool lit(const Plan &, Id room) const;
};
Mesh streetShell(const Plan &, const Building &, const StreetState &, std::optional<Id> place = {});
namespace detail {
void exteriorWalls(Shell &, const Plan &, const Building &, unsigned floor,
                   const StreetState *reduced);
void streetWindow(Mesh &, const Plan &, Use, size_t window, const StreetState &);
// Append the address and both piers before the fittings are finalized.
// The returned emitter exists only when the sconce could be mounted.
std::optional<Vec> appendEntrance(Mesh &fittings, const Plan &,
                                  const Building &, bool reduced = false);
} // namespace detail
// Room trim and window dressings in local metres.
Mesh architecturalDetails(const Plan &, const Building &, unsigned floor);
Mesh diffuser();
} // namespace omg::city::home
