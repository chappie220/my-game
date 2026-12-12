#pragma once

#include "engine/settlement/metro/stream.hpp"

namespace omg::city::metro {
// Append in the page's local metric chart, before projection and finalization.
void yards(Mesh &, const Plan &, const Page &, const Selection &);
} // namespace omg::city::metro
