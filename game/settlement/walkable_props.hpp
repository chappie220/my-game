#pragma once
#include "walkable_plan.hpp"

namespace omg::settlement::walkable {
enum class PropMesh { Box, Post, Taper, Crown };
enum class PropMaterial { Metal, LampGlow, Bark, Leaves, Planter, Seat };
struct StreetPart { Point center,half; PropMesh mesh; PropMaterial material; };
struct StreetProp { Point center,half; std::vector<StreetPart> parts; };
std::vector<StreetProp> streetProps(const Plan&,std::uint64_t seed);
bool streetPropValid(const Plan&,const std::vector<StreetProp>&);
}
