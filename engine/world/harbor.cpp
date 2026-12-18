#include "engine/architecture/archetypes.hpp"
#include "engine/transport/network.hpp"
namespace omg::transport {
const architecture::Archetype &Plot::program() const {
  using enum Zone;
  using P = architecture::Parcel;
  auto parcel = zone == Housing      ? P::Housing
                : zone == Industrial ? (id % 7 == 0 ? P::Utilities : P::Works)
                : zone == Energy     ? P::Utilities
                : (zone == Research || (zone == Commerce && id % 11 == 0))
                    ? P::Campus
                    : P::Centre;
  return architecture::frontage(parcel, id);
}
HarborCity::HarborCity(Id seed, double x)
    : id(city::derive(seed, 620)), terminal(x) {
  // Coast east of the station. Service yards face the two southern tracks.
  using enum Zone;
  for (int i = -2; i <= 1; i++)
    for (int j = -2; j <= 2; j++) {
      Id key = city::derive(id, 621, (i + 2) * 5 + j + 2);
      auto zone = j < -1 ? Industrial : i == 1 || j == 0 ? Commerce : Housing;
      districts.push_back({key, zone, {(i + .5) * 576, (j + .5) * 576}, {}});
    }
  for (int i = -24; i < 8; ++i)
    for (int j = -16; j < 17; ++j) {
      Point p{(i + .5) * 96., (j + .5) * 96.};
      if (std::abs(p.y) < 106 || (std::abs(p.x) < 175 && p.y < 0 && p.y > -190))
        continue;
      auto &d = *std::ranges::min_element(
          districts, {}, [&](auto &v) { return distance(v.center, p); });
      Id key = city::derive(d.id, 622, (i + 24) * 33 + j + 16);
      auto sample = [&](unsigned k) { return geology::fraction(key + k); };
      Point half{19. + sample(4) * 14., 18. + sample(5) * 14.};
      if (i == 0 && j > 0)
        half.x = std::min(half.x, 22.);
      if (i >= 2 && j >= 1 && j < 6)
        continue; // Waterfront renewal district
      if (i >= 6 && j <= -2 && j >= -4)
        continue;
      double height = d.zone == Industrial ? 15. + sample(2) * 11.
                      : d.zone == Housing  ? 23 + sample(2) * 55.
                                           : 40 + sample(1) * 135.;
      lots.push_back(
          {p + Point(terminal, platformY), half, height, d.zone, key});
    }
}
std::optional<double> HarborCity::ground(Point pos) const {
  auto p = pos - Point(terminal, platformY);
  if (p.x < -2304 || p.x > 768 || std::abs(p.y) > 1536)
    return {};
  if (p.x < 72 && ((p.y > -7.15 && p.y < 1.96) || std::abs(p.y + 30) < 2.15 ||
                   std::abs(p.y + 40) < 2.6))
    return {};
  if (std::abs(p.x) < 73 && std::abs(std::abs(p.y) - 12) < .79 &&
      std::abs(std::remainder(p.x, 12.)) < .87)
    return {};
  if (std::abs(p.x) < 72 && std::abs(p.y - 23) < .39 &&
      std::abs(p.x - 1.66) > 2.95)
    return {};
  if (std::abs(p.y - 38.6) < 1.46 && std::abs(p.x) >= 16.91 &&
      std::abs(p.x) < 55.7 && std::abs(std::remainder(p.x, 6.6)) < 2.89)
    return {};
  if (std::abs(p.y - 38.5) < .61 && p.x >= 5.9 && p.x <= 14.21)
    return {};
  if (std::abs(p.y - 32.05) < 1.46 && std::abs(p.x) > 19.8 &&
      std::abs(p.x) < 57.2 && std::abs(std::remainder(p.x, 11.)) < 2.16)
    return {};
  if (p.x >= 16 && p.x < 33 && std::abs(p.y + 45.1) < 1.715)
    return 1.44 - .16 * std::max(0., p.x - 24.);
  if (std::abs(p.y) > 105)
    for (auto &b : lots)
      if (glm::all(glm::lessThan(abs(pos - b.center), b.half + .27)))
        return {};
  return 0.;
}
} // namespace omg::transport
