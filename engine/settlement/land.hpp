#pragma once
#include "engine/settlement/policy.hpp"

namespace omg::city {
// Regional boundaries are great-circle arcs. Local blocks use surveyed metres.
enum class Land {
  Urban,
  Suburban,
  Rural,
  Commercial,
  Industrial,
  Civic,
  Green,
  Agriculture,
  Transport,
  Protected,
  Forest,
  Wetland,
  Grassland,
  Desert,
  Glacier,
  Water,
  Rock
};
struct Area {
  Id id{}, parent{};
  Land use{};
  std::array<glm::dvec3, 4> boundary;
  double area{};
  std::string_view reason;
};
struct LandUse {
  double urban{}, rural{}, farmland{}, transport{}, reserve{}; // m²
  std::vector<Area> zones;
  double farmIntensity{}; // crop density inside a selected production patch
  double area(Land) const;
};
struct Designation {
  Id parent{};
  Preferences demand;
  double industry{}, green{}, commerce{}, civic{}; // urban area shares
  double energy{}, water{}, accessibility{};
};
Designation designation(const Policy &, const RegionProfile &, const LandUse &);
void partition(LandUse &, const RegionProfile &, const Policy &);
double sphericalArea(const std::array<glm::dvec3, 4> &);
std::string_view name(Land);
} // namespace omg::city
