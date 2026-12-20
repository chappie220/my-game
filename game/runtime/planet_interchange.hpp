#pragma once

#include "engine/settlement/continental_highway.hpp"
#include "game/settlement/xiangzhou_site.hpp"

namespace omg::settlement::walkable {
// A junction in the graded street graph, followed by an outbound connector.
// The last station is shared with route.nodes[join]. The resident ramp
// replaces the prefix (fromStart) or suffix of that immutable route.
struct HighwayPortal {
  city::Id corridor, neighbour, street;
  unsigned junction, join;
  bool fromStart;
  std::vector<city::HighwayStation> ramp;
  // Outbound figures include this ramp instead of the trimmed approach.
  // The distant town owns its own last-mile survey.
  city::Road road;
  double meters;
  unsigned bridges{}, tunnels{};
};

std::vector<HighwayPortal>
connectHighways(const planet::Definition &, const city::ContinentalNetwork &,
                city::Id place, const city::Snapshot &, const XiangzhouSite &);
} // namespace omg::settlement::walkable
