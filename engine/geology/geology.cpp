#include "engine/geology/geology.hpp"
namespace omg::geology {
Id mix(Id x) {
  x += 0x9e3779b97f4a7c15ULL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}
double fraction(Id key) { return double(mix(key) >> 11) * 0x1p-53; }
Province Survey::at(V local) const {
  auto q = frame.planet(local) / 18000.;
  double phase = 6.283185307 * fraction(planet.seed);
  double fold = q.x + .35 * q.z + phase + .7 * sin(2 * q.y);
  double flank = q.y - .6 * q.z + sin(q.x + phase);
  double fault = exp(-14 * pow(sin(fold * 3 + .4 * sin(flank * 5)), 2));
  double basin = .5 + .5 * cos(flank);
  return {fault, .5 + .5 * sin(1.7 * fold + flank),
          basin * (.5 + .5 * cos(fold * 2)), basin, fold + .36 * sin(flank)};
}
} // namespace omg::geology
