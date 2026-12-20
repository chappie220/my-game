#pragma once

#include "engine/planet/types.hpp"
#include <optional>

namespace omg::planet {
enum class WaterKind { ocean, lake, river };
struct WaterColumn {
    WaterKind kind;
    std::uint64_t id;
    double elevation; // metres above the ocean datum
    glm::dvec3 normal;
    glm::vec3 current;
    float density;
};
std::optional<WaterColumn> waterColumn(const Definition &, glm::dvec3 radial);
// Reuse the surface sampled on the same unit direction during ecological placement.
std::optional<WaterColumn> waterColumn(const Definition &, glm::dvec3 radial, const Surface &);
// Both Planet render paths carry geological chart weights in the near vertex stream.
Terrain generateFlight(const Definition &, Patch);
Terrain generateHydraulic(const Definition &, Patch);
} // namespace omg::planet
