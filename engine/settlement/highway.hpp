#pragma once
#include "engine/settlement/model.hpp"
#include <string_view>

namespace omg::city {
struct HighwayRules {
  double grade, radius, structure;
};
HighwayRules highwayRules(Road);
enum class Crossing { Surface, RiverBridge, ValleyBridge, Viaduct, Tunnel };
struct AlignmentNode {
  Id id{};
  glm::dvec3 position{};        // east, north, elevation (m)
  double distance{}, terrain{}; // cumulative 3D chainage, ground elevation
  Crossing incoming{};          // segment from previous node
};
struct Structure {
  Id id{};
  Crossing kind{};
  unsigned first{}, last{}; // inclusive node indices
  double meters{}, grade{}, clearance{}, span{}, cover{};
  unsigned spans{}, fans{}, drains{};
  std::vector<unsigned> exits; // node indices
};
struct Alignment {
  Id id{};
  Road road{};
  std::vector<AlignmentNode> nodes;
  std::vector<Structure> structures;
  double meters{}, grade{}, cost{}, surfaceCost{}, bridgeCost{}, tunnelCost{};
  std::string_view failure; // empty on success
  glm::dvec3 at(double distance) const;
  std::span<const AlignmentNode> page(unsigned index,
                                      unsigned segments = 32) const;
};
Alignment alignHighway(Id, Point a, Point b, const Survey &,
                       Road = Road::Highway);
} // namespace omg::city
