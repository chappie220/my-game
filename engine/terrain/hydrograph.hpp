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
Terrain generateHydraulic(const Definition &, Patch);
} // namespace omg::planet
