#pragma once
#include "engine/settlement/global.hpp"
#include "engine/settlement/roads.hpp"

namespace omg::city {
namespace metro {
struct Plan;
enum class StreetClass;
} // namespace metro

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
  // Address hand-off between a regional marker and its surveyed junction.
  // No pavement or implied chord between these two levels of detail.
  bool transfer{};
  Crossing crossing{};
  std::optional<metro::StreetClass> street{};
};
struct AccessNetwork {
  double radius{};
  std::vector<AccessNode> nodes;
  std::vector<AccessLink> links;
  Id source{};
  std::string worldKey{};
  // Import a local road graph and return the street node ID of its gateway.
  Id attach(Id place, const Graph &, glm::dvec3 surveyUp);
  // Import one surveyed network per metropolitan place. Returns the core
  // junction ID. Routing includes transfers, physical linework omits them.
  Id attach(const metro::Plan &);
  // Stable IDs in, dense index path out. Failure yields an empty route.
  Route route(Id from, Id to, Mode mode = Mode::Vehicle) const;
};
// The parcel budget survey is also the input of the local crossing inspector.
AccessNetwork reservationAccess(const GlobalPlan &);
AccessNetwork buildAccess(const GlobalPlan &);
} // namespace omg::city
