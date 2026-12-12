#pragma once

#include "engine/settlement/metro/detail.hpp"

namespace omg::city::metro {
// Continuous heights and color across independently submitted chunks. The
// same river grade is used for close-up camera footing and the visible surface.
class SurveySurface {
public:
  explicit SurveySurface(const Plan &);
  void append(Mesh &, const Plan &, unsigned cell) const;
  double height(const Plan &, unsigned cell, Point) const;
  Mesh surroundings(const Plan &) const;

private:
  struct Patch {
    unsigned cuts{1};
    bool watercourse{};
    unsigned bridge{none};
  };
  struct Corner {
    glm::vec3 color{}, normal{};
    float canopy{}, water{-1.f};
  };
  std::vector<Patch> patches_;
  std::vector<Corner> corners_;
  Vertex vertex(const Plan &, unsigned cell, double u, double v) const;
  double grade(const Plan &, unsigned cell, Point, double u, double v,
               double base, double sampled) const;
};
} // namespace omg::city::metro
