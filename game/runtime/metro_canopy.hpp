#pragma once

#include "engine/settlement/metro/detail.hpp"

namespace omg::city::metro {
// All planting on one immutable page competes for the same detail budget.
// Distances use the page's snapped focus, never the frame-by-frame eye.
struct Canopy {
  struct Tree {
    glm::dvec3 root;
    Id id;
    double height, radius, distance;
    glm::vec3 leaves;
    double clearance{};
    unsigned detail{};
  };
  static constexpr size_t limit = 136000;
  static constexpr std::array<size_t, 5> cost{16, 96, 762, 2656, 4924};
  std::vector<Tree> trees;

  // Append trunks, branches and foliage before the buildings and projection.
  void append(Mesh &);
};
} // namespace omg::city::metro
