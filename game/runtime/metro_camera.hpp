#pragma once
#include "engine/settlement/metro/stream.hpp"

namespace omg::city::metro {
// Resolve the exported district ID in this plan. Offsets follow districts.csv
// order, even if the order of the center table changes.
const District &districtAt(const Plan &, Id, std::int64_t offset = 0);
struct OverviewFrame {
  Point target;
  double range;
};
OverviewFrame overviewFrame(const Plan &, const District *, double aspect,
                            bool orthographic);
struct Stand {
  Point at, forward;
  Id street{};
};
Stand streetStand(const Plan &, const SpatialIndex &, unsigned center,
                  bool inDistrict);

struct Shot {
  glm::dvec3 eye{};
  double yaw{}, pitch{}, range{}, fov{};
  double datum{}; // projected ground z under the camera, in chart metres
  glm::dvec3 forward() const;
  Shot perspective() const;
};
// A continuous free camera flight between two surveyed poses. Navigation
// may redirect a flight from its exact current position and orientation.
struct Flight {
  Shot from, to;
  double elapsed{}, duration{};
  Flight(Shot, Shot);
  Shot advance(double seconds);
  Shot sample(double progress) const;
  bool arrived() const { return elapsed >= duration; }
};
struct Traverse {
  Point seam{}, direction{};
  unsigned before{none}, after{none};
  double from{}, to{};
  explicit Traverse(const Plan &);
  Point location(double t) const;
};
class SurveySurface;
// Follow the field's allocated haul to its market, then public roads to
// the first urban neighborhood. All indices refer to one immutable plan.
struct Fringe {
  unsigned field{none}, service{none}, urban{none};
  std::vector<unsigned> streets;
  double haul{}, distance{};
  explicit Fringe(const Plan &);
  Shot sample(const Plan &, const SpatialIndex &, const SurveySurface &,
              double progress) const;

private:
  struct Station {
    glm::dvec3 position;
    double time;
  };
  std::vector<Station> path_;
  double yaw_{}, turn_{}, marketTime_{};
  void profile(const Plan &, size_t market);
  glm::dvec3 position(double time) const;
};
} // namespace omg::city::metro
