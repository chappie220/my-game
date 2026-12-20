#pragma once
#include "engine/settlement/utilities.hpp"

namespace omg::city {
enum class StructureType { Timber, Masonry, ReinforcedConcrete, Steel };
enum class Cladding { Boards, Render, WeatherproofPanel, InsulatedPanel };
struct FloorEnvelope {
  Id id{};
  double base{}, ceiling{};
  Polygon boundary, inside; // CCW slab and clear boundary in survey metres
  Polygon courtyard;        // clockwise inner void, including its wall
};
struct Opening {
  Id id{};
  unsigned floor{}, wall{};          // zero based, wall 0 faces the street
  std::array<glm::dvec3, 4> corners; // actual glazing, bottom-left first
  glm::dvec3 outward{};
  bool operable{};
};
struct Envelope {
  Id building{}, parcel{};
  Use use{};
  Polygon footprint;
  double orientation{}, height{}, foundation{}, wallThickness{};
  StructureType structure{};
  Cladding cladding{};
  glm::vec3 finish{};
  Roof roof{};
  Opening entrance;
  std::vector<Opening> windows;
  std::vector<FloorEnvelope> floors;
  std::array<std::optional<Terminal>, 4> services; // Utility order
  bool planetary{};
};
// Complete the surveyed exterior using the actual clear spans of its rooms.
void layOutWindows(Envelope &,const Building &);
// Roof, setbacks and foundation only, for a shell with real openings.
Mesh buildingCover(const Building &, std::optional<Id> place = {});
// Generate on demand, from the same floor sections and bays as the near mesh.
Envelope envelope(const Building &, const Utilities &);
} // namespace omg::city
