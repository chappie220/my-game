#pragma once
#include "engine/planet/types.hpp"
#include <array>
#include <span>

namespace omg::planet {
enum class Landform { Ridge, Canyon, Fan, Plateau, Coast };

// Shared by the erosion simulator and the planetary skeleton. The first five
// channels select a geological regime; dx/dy are the uphill unit vector.
constexpr std::array<float, 10> terrainCondition(Landform kind, float dx, float dy, float grade,
                                                  float incision, float elevation) {
    std::array<float, 10> result{};
    result[static_cast<unsigned>(kind)] = 1.f;
    result[5] = dx;
    result[6] = dy;
    result[7] = grade;
    result[8] = incision;
    result[9] = elevation / 4000.f;
    return result;
}

void diffuseTerrain(const Definition &, Tile, Landform, std::span<Surface>, std::span<glm::dvec3>);
} // namespace omg::planet
