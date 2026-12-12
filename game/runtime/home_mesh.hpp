#pragma once
#include "engine/settlement/furnishing.hpp"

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
};
inline Vec porchBulb(const Plan &p) {
  const auto &cut = p.doors.front().closed;
  return {cut.center().x, -.554, cut.hi.z + .113};
}
Shell buildShell(const Plan &, const Building &, unsigned floor);
// Fixed near-view trim, window dressings and address hardware. Local metres.
Mesh architecturalDetails(const Plan &, const Building &, unsigned floor);
Mesh diffuser();
} // namespace omg::city::home
