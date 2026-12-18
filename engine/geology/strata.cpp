#include "engine/geology/strata.hpp"
namespace omg::geology {
Bed strata(const Survey &s, V p) {
  auto a = s.at(p);
  auto r = s.frame.planet(p);
  double t = 1.6 + 3 * a.basin;
  double h = glm::length(r) - s.planet.radius + 3 * sin(.02 * r.x + .03 * r.y) +
             6 * a.fault;
  double d = h / t;
  return {a.volcanic > .78         ? Rock::Basalt
          : a.karst > .46          ? Rock::Limestone
          : h < -115               ? Rock::Granite
          : int(floor(d)) % 3 == 0 ? Rock::Shale
                                   : Rock::Sandstone,
          (d - floor(d)) * t, t};
}
} // namespace omg::geology
