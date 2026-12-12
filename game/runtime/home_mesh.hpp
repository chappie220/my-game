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
inline Vec porchBulb(const Plan &p) {
  const auto &cut = p.doors.front().closed;
  return {cut.center().x, -.554, cut.hi.z + .113};
}
Shell buildShell(const Plan &, const Building &, unsigned floor);
namespace detail {
// Append the address and both piers before the fittings are finalized.
// The returned emitter exists only when the sconce could be mounted.
std::optional<Vec> appendEntrance(Mesh &fittings, const Plan &,
                                  const Building &);
} // namespace detail
// Room trim and window dressings in local metres.
Mesh architecturalDetails(const Plan &, const Building &, unsigned floor);
Mesh diffuser();
} // namespace omg::city::home
