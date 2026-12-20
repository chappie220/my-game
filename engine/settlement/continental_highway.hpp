#pragma once
#include "engine/settlement/global.hpp"
#include "engine/settlement/highway.hpp"
#include "engine/terrain/road_sample.hpp"

namespace omg::city {
// Clearance is measured to the soffit, not to the top of the wearing course.
inline constexpr double girderDepth = 2.15;
inline constexpr double channelHeadroom = 4.;
struct HighwayTown {
  Id id{};
  glm::dvec3 up{};
  Id continent{};
  bool major{};
};
struct HighwayStation {
  glm::dvec3 position{}, tangent{}, up{};
  double distance{}, grade{}, halfWidth{}, terrain{};
  Crossing incoming{};
};
struct ContinentalEdge {
  Id id{};
  unsigned a{}, b{}; // town indices, independent of the regional survey grid
  Road road{};
  double meters{}, cost{};
  bool bridge{};
  unsigned bridges{}, tunnels{};
};
struct ContinentalRoute {
  ContinentalEdge edge;         // a and b index towns, in increasing order
  std::vector<glm::dvec3> path; // dry horizontal control points
  std::vector<HighwayStation> nodes;
  std::vector<Structure> structures;
  bool reliefLink{};
};
struct HighwayPage {
  unsigned route{}, first{}, last{}; // inclusive, one shared seam station
  glm::dvec3 center{};
  double radius{};
};
struct ContinentalNetwork {
  std::vector<HighwayTown> towns;
  std::vector<ContinentalRoute> routes;
  std::vector<HighwayPage> pages;
  // ECEF metres. Return canonical page indices, independent of traversal.
  std::vector<unsigned> query(glm::dvec3 position, double radius) const;
  std::span<const HighwayStation> stations(unsigned page) const;
  std::vector<unsigned> connections(Id place) const;

private:
  struct Branch {
    glm::dvec3 lo, hi;
    unsigned first, end, right;
  };
  std::vector<Branch> branches_;
  std::vector<unsigned> order_;
  std::map<Id, std::vector<unsigned>> incident_;
  void index();
  friend void planHighways(GlobalPlan &, unsigned);
};
ContinentalNetwork routeContinents(const GlobalPlan &, GenerationQueue &);
std::optional<std::vector<glm::dvec3>>
coastalDetour(const planet::Definition &, glm::dvec3 a, glm::dvec3 b);
void engineerHighway(const planet::Definition &, ContinentalRoute &);
} // namespace omg::city
