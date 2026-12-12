#pragma once

#include "engine/settlement/interior.hpp"
#include "engine/settlement/site.hpp"

namespace omg::city {

// Each pair of survey samples fixes a cross section. Keep the diagonal
// consistent with the soil used by the foot solver and by the paver mesh.
inline void appendGroundStrip(Mesh &m, const Grid &grid, Point a, Point b,
                              double width, glm::vec3 tint, double lift) {
  double len = glm::distance(a, b);
  if (len < 1e-6)
    return;
  Point v = (b - a) / len;
  Point n = Point(-v.y, v.x) * (.5 * width);
  unsigned segments = unsigned(std::ceil(len / 2.));
  for (unsigned k = 0; k <= segments; ++k) {
    auto p = glm::mix(a, b, double(k) / segments);
    unsigned i = m.vertices.size();
    for (auto q : {p - n, p + n}) {
      auto clamped = glm::clamp(q, Point(-grid.extent()), Point(grid.extent()));
      m.vertices.push_back(
          {glm::vec3(q, grid(clamped).height + lift), {0, 0, 1}, tint});
    }
    if (k)
      m.indices.insert(m.indices.end(), {i - 2, i, i + 1, i - 2, i + 1, i - 1});
  }
}

namespace home {
inline constexpr double approachWidth = 1.91;
inline Point approachStart(const Parcel &parcel) {
  auto u = glm::normalize(parcel.boundary[1] - parcel.boundary[0]);
  return parcel.access + .8 * Point(u.y, -u.x);
}
inline void appendApproach(Mesh &m, const Grid &grid, const Parcel &parcel,
                           const Building &building) {
  appendGroundStrip(m, grid, approachStart(parcel), building.entrance,
                    approachWidth, {.53, .46, .34}, approachLift);
}
} // namespace home
} // namespace omg::city
