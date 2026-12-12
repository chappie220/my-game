#pragma once

#include "engine/settlement/metro/detail.hpp"

namespace omg::city::metro {
// Private space derived from one live parcel. No new frontage, public space,
// employment or agricultural land is credited to the metropolitan ledger.
enum class YardUse {
  KitchenGarden,
  ShadeCourt,
  Badminton,
  Terrace,
  Parking,
  Service
};
struct ShadeTree {
  Point center;
  double radius; // unpruned crown, m
  bool operator==(const ShadeTree &) const = default;
};
struct Courtyard {
  Id id{};
  YardUse use{};
  Quad boundary{}, approach{}, activity{};
  // The first approach edge is the gate on the parcel's street frontage.
  // On foot the path continues to the activity. Vehicles use the open apron.
  std::optional<Quad> path;
  unsigned bays{}; // 2.6 m parking stalls or 3.6 m service positions
  std::array<ShadeTree, 6> trees{};
  unsigned treeCount{};
  double greenness{}, shade{}, heritage{}; // local material weights [0,1]
  bool operator==(const Courtyard &) const = default;
};
// No usable rear, no safe side entrance, or restricted access => no yard.
std::optional<Courtyard> courtyard(const Plan &, const Lot &);
} // namespace omg::city::metro
