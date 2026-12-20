#pragma once
#include "game/runtime/planet_interchange.hpp"

namespace omg::city {
// Engineering ribbons in a survey chart. Rebuilt only on page/LOD changes.
enum class RoadLens { District, Flight, Engineering };
std::shared_ptr<const Mesh>
highwayPreview(const ContinentalNetwork &, const planet::Definition &,
               const planet::Tangent &, RoadLens,
               std::span<const settlement::walkable::HighwayPortal> = {});
// A real bridge and adjacent tunnel, or an explicit unsupported capture.
glm::dvec3 structureFocus(const ContinentalNetwork &);
} // namespace omg::city
