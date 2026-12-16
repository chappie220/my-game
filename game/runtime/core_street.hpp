#pragma once
#include "engine/renderer/frame.hpp"
#include "game/settlement/walkable_props.hpp"
#include <span>

namespace omg::settlement::walkable {
void appendCoreStreet(std::vector<Draw> &, const Plan &, bool parking, bool surveyed,
                      std::span<const StreetProp>);
}
