#pragma once
#include "game/runtime/planet_interchange.hpp"

namespace omg::city {
// Optional engineering diagram. Physical road meshes belong to HighwayStream.
std::shared_ptr<const Mesh>
highwayPreview(const ContinentalNetwork &, const planet::Definition &,
               const planet::Tangent &);
// A real bridge and adjacent tunnel, or an explicit unsupported capture.
glm::dvec3 structureFocus(const ContinentalNetwork &);
} // namespace omg::city
