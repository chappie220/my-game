#pragma once
#include "engine/settlement/region.hpp"
#include "engine/settlement/site.hpp"

namespace omg::city {
struct Field {
  Id id{};
  Polygon boundary;
  Crop crop{};
  double area{}, suitability{}, irrigation{}; // m², [0,1], L/day
  Practice practice{};
  bool terrace{};
  Id farm{};
};
std::vector<Field> cultivate(const Layout &, const Grid &, const Graph &,
                             std::span<const Parcel>, const Farming &,
                             std::span<const Block> blocks = {});
} // namespace omg::city
