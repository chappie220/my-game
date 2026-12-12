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
  // A bridge's owning street page can be several cells from the deck.
  std::vector<unsigned> bridges;
  // Potential dry river margins, refined by the submitted surface at load.
  std::vector<bool> banks;
  explicit SpatialIndex(const Plan &);
  unsigned locate(const Plan &, Point) const;
  std::vector<Selection> select(const Plan &, Point, double altitude,
                                StreamBudget = {},
                                std::span<const Selection> previous = {}) const;
};
// Key zero identifies the permanent cover. Return to either endpoint
// without swapping the two complementary pixel masks at mid-transition.
struct Transition {
  Id previous{}, current{};
  double elapsed{1.};
  bool active() const { return elapsed < 1.; }
  void begin(Id);
  void advance(double seconds, Id desired);
  float weight() const;
};
Id editId(const Changes &);
Id pageKey(const Plan &, const Selection &, Id edits);
} // namespace omg::city::metro
