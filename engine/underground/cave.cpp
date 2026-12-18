#include "engine/underground/cave.hpp"
#include "engine/geology/groundwater.hpp"
#include "engine/geology/strata.hpp"
#include <algorithm>
namespace omg::underground {
using enum Kind;
Passage skeleton(const geology::Survey &s, Kind k, V p) {
  auto a = s.at(p);
  auto bed = geology::strata(s, p);
  return {k, p, a.strike + bed.horizon + int(k),
          k == Drift     ? 3.
          : k == Fissure ? 2.1 + a.volcanic * .38
                         : 3.1 + a.karst,
          -2.05 + .047 * geology::table(s, p)};
}
double Passage::daylight(double run) const {
  return 1. - glm::smoothstep(3., 13., run);
}
double Passage::floor(Point p) const {
  double z = -.143 * std::clamp(p.y - 4., 0., 25.);
  if (kind == Drift)
    return z;
  if (kind == River)
    z = std::max(z, lake + .49) -
        2.2 * glm::smoothstep(.32, 2.4, p.x + .62 * sin(p.y * .52)) *
            glm::smoothstep(9., 16., p.y);
  return z + .086 * sin(1.2 * p.x + .6 * p.y) * sin(.86 * p.y) +
         .037 * sin(2.4 * p.y + phase);
}
namespace {
double blend(double a, double b, double k) {
  double h = std::max(k - std::abs(a - b), 0.) / k;
  return std::min(a, b) - k * .25 * h * h;
}
} // namespace
double Passage::voidDistance(V p) const {
  double x = p.x, y = p.y, z = p.z - floor(p);
  bool mine = kind == Drift;
  double hall = exp(-pow((y - 24.) / 8., 2));
  double t = phase + .38 * y;
  double center = mine ? 0. : .52 * sin(t) + .32 * sin(.81 * y);
  double w = span + (mine ? .72 : kind == Fissure ? 2.1 : 5.2) * hall;
  double h = mine ? 5.25 : kind == Fissure ? 7 + 5 * hall : 4.7 + 5.8 * hall;
  double rise = std::max(0., z - h * .42);
  double u = (x - center - (kind == Fissure ? .19 * z : 0.)) / w;
  double side = (hypot(u, rise / (h * .58)) - 1) * w;
  if (!mine) {
    double layer = sin(2.35 * z + .9 * sin(x * .9) + y * .44);
    side += glm::smoothstep(.5, 1.46, std::abs(x)) *
            (.34 * sin(y * 1.17 + .38 * z) * sin(x * 1.73 + z) +
             .18 * cos(1.77 * x + .53 * z + y) + .087 * layer);
    if (kind == Fissure)
      side += .46 * std::abs(sin(y * 1.27 + z * .27)) - .21;
  }
  double trunk = std::max(side, y - 34.8 + .33 * cos(x));
  // Lateral adit and a blind vertical chimney stop short of the ridge.
  double branch =
      std::max({hypot(y - 22. + .16 * x, std::max(0., z - 1.25)) - 2.1,
                std::abs(x) - 10., x});
  double shaft = std::max(hypot(x + 7.9, y - 20.4) - 1.32, z - 8.8);
  return std::max(-z, blend(trunk, blend(branch, shaft, .7), 1.2));
}
double Passage::density(V p) const {
  double x = p.x, y = p.y;
  double rock = sin(1.53 * x + .3 * y) * sin(y * .91 + p.z * 1.15) +
                .51 * cos(y * 1.81 + x * .66) + .39 * sin(2.47 * p.z + x);
  double top = 13.9 - .068 * x * x -
               .075 * pow(std::max(0., std::abs(y - 21.) - 8.), 2) + .64 * rock;
  double hill =
      std::max({p.z - top, -8.23 - p.z, std::abs(x) - 14.65 + .28 * rock,
                std::abs(y - 21.) - 18.8 + .25 * rock});
  return -blend(-hill, voidDistance(p), .65);
}
} // namespace omg::underground
