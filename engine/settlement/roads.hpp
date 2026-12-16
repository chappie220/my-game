#pragma once
#include "engine/settlement/model.hpp"

namespace omg::city {
enum class Mode { Pedestrian, Vehicle };
struct Route {
  double seconds{std::numeric_limits<double>::infinity()};
  std::vector<unsigned> nodes, edges;
};
// Bidirectional access. An empty route with infinite cost means disconnected.
Route navigate(const Graph &, unsigned from, unsigned to, Mode);
// Reconstruct the pre-setback reservation from a paved junction (CCW).
Polygon exclusionZone(const Graph &, const Intersection &);
enum class Marking { None, CenterDash, CenterSolid, Crosswalk, StopLine };
Marking marking(const Edge &, double station, double stopDistance);
} // namespace omg::city
