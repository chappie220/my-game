#pragma once

#include "engine/settlement/metro/detail.hpp"

namespace omg::city::metro {
// The permanent cover consists of block statistics. Finer layers replace
// individual neighborhoods only after a complete immutable page is ready.
enum class Lod { Metropolitan, District, Neighborhood, Building };

struct Selection {
  unsigned cell;
  Lod lod;
  Point focus{}; // Quantized only for facade/streetscape detail.
  bool operator==(const Selection &) const = default;
};
struct StreamBudget {
  unsigned pages{288}, facades{12};
  double districtRadius{4600.}, neighborhoodRadius{1550.}, buildingRadius{230.};
};
struct Chunk {
  Point minimum, maximum;
  std::vector<unsigned> cells;
};
struct SpatialIndex {
  Id revision;
  std::vector<Chunk> chunks;
  std::vector<std::vector<unsigned>> streets;
  explicit SpatialIndex(const Plan &);
  std::vector<Selection> select(const Plan &, Point, double altitude,
                                StreamBudget = {}) const;
};
Id editId(const Changes &);
Id pageKey(const Plan &, const Selection &, Id edits);
} // namespace omg::city::metro
