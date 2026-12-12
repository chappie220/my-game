#pragma once
#include "game/runtime/metro_canopy.hpp"
#include "game/runtime/metro_geometry.hpp"

namespace omg::city::metro {
glm::vec3 cropTint(Crop, double quality, Id);
// Plant on the triangles actually submitted for this cell. A stand can cross
// the edge of a settlement without creating farm parcels or residential lots.
void groves(Mesh &, Canopy &, const CityModel &, const Page &,
            const Selection &);
} // namespace omg::city::metro
