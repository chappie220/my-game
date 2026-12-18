#include "engine/geology/deposits.hpp"
namespace omg::geology {
V Deposit::extent() const {
  return glm::abs(axis) * half.x + glm::abs(V(-axis.y, axis.x, 0)) * half.y +
         V(0, 0, half.z);
}
double Deposit::richness(V point) const {
  V p = point - center;
  double x = dot(p, axis), y = dot(p, V(-axis.y, axis.x, 0));
  double r = length(V(x, y, p.z) / half);
  double pocket = exp(-4 * pow(sin(.53 * x + fraction(id) * 6.28), 2));
  return grade * glm::smoothstep(0., .45, 1 - r) * (.65 + .35 * pocket);
}
Id Deposit::remaining(const Depletion &d) const {
  auto it = d.find(id);
  if (it == d.end())
    return tonnes;
  if (it->second > tonnes)
    throw std::invalid_argument("extraction exceeds reserve");
  return tonnes - it->second;
}
Status Deposit::status(const Depletion &d) const {
  auto n = remaining(d);
  return !n            ? Status::Exhausted
         : n == tonnes ? Status::Virgin
                       : Status::Working;
}
bool Deposit::extract(Depletion &d, Id amount) const {
  if (!amount)
    throw std::invalid_argument("empty extraction");
  if (amount > remaining(d))
    return false;
  d[id] += amount;
  return true;
}
Deposit vein(const Survey &s, Resource type, V c, Id feature) {
  Id id = mix(mix(s.planet.seed) ^ mix(s.region) ^ mix(feature) ^
              mix(700 + unsigned(type)));
  auto p = s.at(c);
  auto bed = strata(s, c);
  using enum Resource;
  bool seam = type == Coal || type == Oil || type == Gas || type == Salt;
  bool rare =
      type == Gold || type == Silver || type == Uranium || type == RareEarth;
  double angle = p.strike + .18 * fraction(id);
  V size{(rare   ? 6.
          : seam ? 125.
                 : 24.) *
             (1. + fraction(id + 1)),
         seam   ? 42.
         : rare ? 1.4
                : 4.6,
         bed.thickness * (seam ? .4 : .79)};
  double richness = seam                ? p.basin
                    : type == Limestone ? p.karst
                                        : (p.fault + p.volcanic) * .5;
  return {id,
          s.region,
          type,
          c,
          {cos(angle), sin(angle), 0},
          size,
          Id(4.18879 * size.x * size.y * size.z * (seam ? 1. : 2.6)),
          (rare ? .00008 : .72) *
              (.15 + .55 * richness + .3 * fraction(id + 2))};
}
std::vector<Deposit> explore(const Survey &s, V center) {
  std::vector<Deposit> out;
  for (unsigned k = 0; k < names.size(); k++) {
    auto type = Resource(k);
    auto p = s.at(center);
    double score = k >= 3 && k <= 5 ? p.basin
                   : k == 11        ? p.karst
                   : k % 2          ? p.volcanic
                                    : p.fault;
    if (score < .32)
      continue;
    Id key = mix(s.region + 31 * k + s.planet.seed);
    V along{cos(p.strike), sin(p.strike), 0};
    V core =
        center + V{600 * fraction(key) - 300, 600 * fraction(key + 1) - 300,
                   -20. - 150 * fraction(key + 2)};
    for (int i = -2; i <= 2; i++)
      out.push_back(vein(
          s, type, core + along * (i * 29.) + V(0, 0, 1.4 * sin(i)), 20 + i));
  }
  return out;
}
} // namespace omg::geology
