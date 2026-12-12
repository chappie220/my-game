#pragma once
#include "engine/settlement/land.hpp"

namespace omg::city {
// Local land-use plan. A zone owns a whole block, including unbuilt buffers.
struct LocalZone {
  Id id{}, block{}, parent{};
  Land use{};
  std::string_view reason;
  Polygon boundary;
  double area{};
  std::string_view subtype;
  double buffer{}; // minimum separation in metres for the active conflict
  Id constraint{}; // source of the separation rule, zero outside buffers
};
struct Compatibility {
  static constexpr auto count = unsigned(Land::Rock) + 1;
  std::array<std::array<double, count>, count> separation{}; // metres
  double heavyMultiplier{2.}, downwindMultiplier{1.4};
  Compatibility();
  void set(Land, Land, double meters);
  double distance(Land, Land) const;
};
double separation(const Polygon &, const Polygon &);
std::vector<LocalZone> zoneBlocks(const Layout &, const Graph &, Blocks &,
                                  const Survey &, const Designation &,
                                  const Compatibility & = {});
} // namespace omg::city
