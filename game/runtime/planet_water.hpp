#pragma once
#include "engine/physics/character_locomotion.hpp"
#include "engine/planet/types.hpp"

namespace omg::planet {
// Playable tiles retain the bathymetric bed below visible water.
Terrain playableTerrain(const Definition &, Patch);
physics::WaterResult waterAt(const Definition &, const physics::rigid::StaticView &,
                             glm::dvec3 foot, glm::vec3 up, float height);
} // namespace omg::planet
