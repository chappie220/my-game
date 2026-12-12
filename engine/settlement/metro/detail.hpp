#pragma once

#include "engine/settlement/edits.hpp"
#include "engine/settlement/fields.hpp"
#include "engine/settlement/metro/plan.hpp"

namespace omg::city::metro {
struct Lot {
  Id id{}; // journal key, equal to building.parcel
  unsigned block{}, street{};
  Quad boundary{};
  Point access{};
  Building building;
};
struct Page {
  Id id{};
  unsigned cell{};
  std::vector<Lot> lots;
  std::vector<Field> fields;
  double parcelMs{}, buildingMs{};
};
// Validate the complete journal against an immutable revision once at load
// or before committing a change. Returns sorted, unique block indices.
// Page generation alone cannot detect edits that no longer have a target.
std::vector<unsigned> affectedBlocks(const Plan &, const Changes &);
Page generate(const Plan &, unsigned cell, const Changes & = {});
Point coordinates(const Neighborhood &, Point);
double ground(const Neighborhood &, Point);
double pavement(const Plan &, unsigned cell, Point);
} // namespace omg::city::metro
