#pragma once

#include "game/runtime/highway_slice.hpp"

namespace omg::planet {
// Apply before publishing the terrain lease. The supplied slices include
// adjoining pages in the cut/fill footprint, including any active ramp.
void gradeHighways(Terrain &, std::span<const HighwaySlice>);
// ECEF position in metres, with a horizontal clearance for the specimen.
bool highwayReserve(glm::dvec3 position, double radius, std::span<const HighwaySlice>);
} // namespace omg::planet
