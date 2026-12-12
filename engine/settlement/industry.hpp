#pragma once
#include "engine/settlement/utilities.hpp"
#include "engine/settlement/zoning.hpp"

namespace omg::city {
struct Feed {
  Id terminal{};
  double demand{}, served{};
  double shortage() const { return demand - served; }
};
struct Plant {
  Id id{}, building{}, zone{}, freight{}, treatment{};
  Polygon loading;
  Feed water, power, drain;
  double wastewater{}, capacity{}, treated{}; // m³/h, peak design hour
  double captured{}, residual{}; // kg/h pollutant load at commissioned plants
  double buffer{-1}; // measured minimum separation to a sensitive zone, m
  bool separated{}, operational{};
  std::string_view reason;
};
std::vector<Plant> commission(const Graph &, std::span<const LocalZone>,
                              std::span<const Parcel>,
                              std::span<const Building>, const Utilities &,
                              Point wind = {}, const Compatibility & = {});
} // namespace omg::city
