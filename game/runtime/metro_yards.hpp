#pragma once

#include "engine/settlement/metro/stream.hpp"
#include "game/runtime/metro_canopy.hpp"

namespace omg::city::metro {
// Append in the page's local metric chart, before projection and finalization.
void yards(Mesh &, const Plan &, const Page &, const Selection &, Canopy &);
} // namespace omg::city::metro
