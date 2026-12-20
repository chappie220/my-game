#pragma once
#include "engine/renderer/material.hpp"
#include "engine/renderer/mesh.hpp"

namespace omg::env {
// Row-major chart order, shared with the Planet facade schedule and city.glsl.
enum class CityMap { asphalt, paver, curb, redBrick, greyBrick, cement, limestone,
                     stucco, timber, steel, roofGravel, roofTile };
const Material &cityAtlas();
const Material &interiorAtlas();
// Keep the traffic channels intact. The fragment stage recovers Paving before
// evaluating markings, water, and tire tracks.
inline void cityPaving(Mesh &mesh) {
    for (auto &v : mesh.vertices)
        v.metalRough.y += 34.f;
}
}
