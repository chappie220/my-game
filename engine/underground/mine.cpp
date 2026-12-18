#include "engine/underground/mine.hpp"
namespace omg::underground {
std::expected<Mine, Unbuilt> prospect(const geology::Survey &s,
                                      std::optional<double> freightY) {
  if (!freightY || std::abs(*freightY - 38) > 18)
    return std::unexpected(Unbuilt::NoRoad);
  std::optional<Mine> result;
  double best = 0;
  // Survey adjacent iron lenses along the shallow outcrop above the haul road.
  for (unsigned i = 0; i < 7; i++) {
    auto ore = geology::vein(s, geology::Resource::Iron,
                             {-143. + 2 * i, 68, -2.1}, 240 + i);

    V portal{ore.center.x, ore.center.y - 30., 0};
    auto sample = [&](V q) {
      return planet::sample(s.planet, planet::unitDirection(s.frame.planet(q)))
          .height;
    };
    double gradeCost =
        std::abs(sample(portal) - sample({portal.x, *freightY, 0}));
    auto drift = skeleton(s, Kind::Drift, portal);
    double depth = ore.center.z - drift.floor(Point(ore.center - portal));
    double merit = ore.grade / (1. + .25 * gradeCost);
    if (ore.grade < .1 || depth < 0 || depth > 3.8 || merit <= best)
      continue;
    best = merit;
    result = Mine{drift, ore};
  }
  if (!result)
    return std::unexpected(Unbuilt::NoOre);
  return *result;
}
} // namespace omg::underground
