#pragma once
#include "game/runtime/metro_canopy.hpp"

namespace omg::city::metro {
inline constexpr glm::vec3 asphalt{.074, .081, .088};
inline constexpr glm::vec3 gravel{.286, .207, .124};
// Shared curb line for both the citywide plant cover and local park paths.
Quad publicSpaceOutline(const Plan &, const Block &);
// Append to an unfinalized page in metropolitan (east,north,elevation) metres.
// The caller supplies the tessellated ground, building meshes, and the unique
// street indices owned by this page. An empty road list emits just the
// public spaces for a district with coarse streets. No references survive.
void streetscape(Mesh &, const Plan &, const Page &,
                 std::span<const unsigned> streets, Point focus,
                 double detailRadius, Canopy &);
} // namespace omg::city::metro
