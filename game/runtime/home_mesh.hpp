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
  Mesh structure, fittings, panes, ceiling;
  std::vector<Sash> sliders;
  std::vector<LightFixture> lamps;
};
Shell buildShell(const Plan &, const Building &, unsigned floor);
// Fixed near-view trim, window dressings and address hardware. Local metres.
Mesh architecturalDetails(const Plan &, const Building &, unsigned floor);
Mesh doorPanel(const Door &);
Mesh diffuser();
} // namespace omg::city::home
