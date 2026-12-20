#pragma once
#include "engine/physics/static_chunk.hpp"
#include "engine/renderer/material.hpp"
#include "engine/settlement/continental_highway.hpp"

namespace omg::planet {
// Borrowed immutable alignment. [first,last] are station indices, including
// both ends.
struct HighwaySlice {
  city::Id id;
  city::Road road;
  std::span<const city::HighwayStation> nodes;
  std::span<const city::Structure> structures;
  unsigned first, last;
  bool ramp;
  double uvOrigin; // add distance * uvSign, in metres
  double uvSign;
};
struct HighwayGeometry {
  glm::dvec3 origin; // vertices in ECEF axes relative to origin
  Mesh mesh;
  std::vector<physics::rigid::WorldTriangle> collision;
};
HighwayGeometry buildHighway(const Definition &, const HighwaySlice &);
std::vector<Material> highwayMaterials();
} // namespace omg::planet
