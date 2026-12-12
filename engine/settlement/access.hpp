#pragma once
#include "engine/settlement/global.hpp"
#include "engine/settlement/roads.hpp"

namespace omg::city {
enum class RoadClass {
  Motorway,
  Expressway,
  Primary,
  Secondary,
  Tertiary,
  Local,
  Rural,
  Agricultural,
  Pedestrian
};
struct RoadStandard {
  double width, speedKmh, capacityPerHour, maxGrade, minRadius, costPerMeter;
  bool controlled;
};
RoadStandard standard(RoadClass);
enum class AccessKind {
  Settlement,
  Junction,
  Boundary,
  Interchange,
  Toll,
  Service,
  Rest,
  Street
};
struct AccessNode {
  Id id{};
  glm::dvec3 up{};
  AccessKind kind{};
};
struct AccessLink {
  Id id{}, corridor{}; // zero corridor for local streets and rural feeders
  unsigned a{}, b{};   // indices into AccessNetwork::nodes
  RoadClass road{};
  double meters{}, cost{};
  bool ramp{};
};
struct AccessNetwork {
  double radius{};
  std::vector<AccessNode> nodes;
  std::vector<AccessLink> links;
  // Import a local road graph and return the street node ID of its gateway.
  Id attach(Id place, const Graph &, glm::dvec3 surveyUp);
  // Stable IDs in, dense index path out. Failure yields an empty route.
  Route route(Id from, Id to, Mode mode = Mode::Vehicle) const;
};
AccessNetwork buildAccess(const GlobalPlan &);
} // namespace omg::city
