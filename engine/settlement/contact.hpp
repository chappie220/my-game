#pragma once
#include "engine/settlement/stream.hpp"
namespace omg::city {
enum class Surface { Terrain, Roadway, Sidewalk, Intersection, Building };
struct Contact {
  Surface surface;
  double elevation;
  glm::dvec3 normal;
  Id building{};
};
// Highest solid contact at a vertical probe. Buildings use their conservative
// envelope.
Contact probe(const Snapshot &, Point);
} // namespace omg::city
