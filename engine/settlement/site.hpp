#pragma once
#include "engine/settlement/highway.hpp"
#include "engine/settlement/land.hpp"
#include "engine/settlement/region.hpp"
#include <array>
#include <optional>
namespace omg::city {
struct Weights {
  double terrain{2}, foundation{1}, water{1}, climate{1}, resources{1},
      transport{1}, flood{2}, slope{1}, ecology{1};
};
// Jobs share the frozen weather and copy only the selected design.
struct RegionalDesign {
  Id plan{};
  std::shared_ptr<const PlanningClimate> climate;
  Point corridor{}; // preferred main street axis; zero if isolated
  double density{}, spacing{}, aspect{}, drainage{};
  Architecture architecture;
  Farming farming;
  Designation zoning{};
  Id residents{};
  bool landscape{}, shorefront{};
  std::shared_ptr<const Alignment> alignment{};
  std::optional<glm::dvec3> farmReserve{}; // derived from the immutable plan
};
struct Config {
  planet::Definition world;
  Id settlement{1};
  unsigned generator{2}, configuration{1}, environment{1};
  Kind kind{Kind::Village};
  unsigned rings{1};
  glm::dvec3 anchor{-.2035210376, .3498218489, .9144418305};
  Weights weights;
  std::optional<RegionalDesign> region{};
  Id key() const;
};
Config scenario(std::string_view name);
struct Candidate {
  glm::dvec3 up;
  Point offset;
  Ground ground;
  double temperature{}, precipitation{}, river{}, score{};
  std::array<double, 9> terms{};
  std::string rejected;
  Point corridor;
  bool continuous{}; // enough gentle ground for a street grid
};
struct Site {
  std::vector<Candidate> candidates;
  std::optional<unsigned> chosen;
  Layout layout;
  double wetness{};
};
struct SiteFailure {
  unsigned candidate;
  std::string reason;
};
// Preliminary terrain survey. Detailed generation can reject candidates that
// cannot support a connected street and block after the 2 m survey.
Site selectSite(const Config &, std::span<const SiteFailure> failures = {});
// Immutable regular survey. Sample on exactly the same diagonal as the visible
// ground.
class Grid {
  unsigned side_{};
  std::vector<Ground> cells_;

public:
  static constexpr double pitch = 2;
  Grid(const Config &, const Site &);
  // Apply an engineered grade to a private copy before publishing it.
  template<class Elevation> void grade(Elevation elevation) {
    for (unsigned i = 0; i < cells_.size(); ++i)
      cells_[i].height = elevation(point(i), cells_[i].height);
  }
  Ground operator()(Point) const;
  double extent() const { return (side_ - 1) * pitch * .5; }
  unsigned side() const { return side_; }
  const Ground &at(unsigned i) const { return cells_.at(i); }
  Point point(unsigned i) const {
    return Point(i % side_, i / side_) * pitch - extent();
  }
};
} // namespace omg::city
