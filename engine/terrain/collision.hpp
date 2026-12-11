#pragma once
#include "engine/planet/types.hpp"
#include <optional>

namespace omg::planet {
// Planet-local metres. Hits refer to the currently stitched triangle surface.
std::optional<Hit> raycast(const Terrain &, glm::dvec3 origin, glm::dvec3 ray, double maxDistance = 1.e10);
std::optional<Hit> ground(const Definition &, const Terrain &, glm::dvec3 direction);
} // namespace omg::planet
