#pragma once
#include "engine/physics/character_locomotion.hpp"
#include "engine/planet/types.hpp"

namespace omg::planet {
// Playable tiles retain the bathymetric bed below visible water.
Terrain playableTerrain(const Definition &, Patch);
// Flight follows the higher of the active bed and the local free surface.
glm::dvec3 flightDatum(const Definition &, glm::dvec3 support);
physics::WaterResult waterAt(const Definition &, const physics::rigid::StaticView &,
                             glm::dvec3 foot, glm::vec3 up, float height);
} // namespace omg::planet
