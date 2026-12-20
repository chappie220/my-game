#pragma once
#include "engine/renderer/frame.hpp"
#include "engine/settlement/continental_highway.hpp"
#include <span>
#include <tuple>

namespace omg::city {
// The caller owns both immutable publications for the lifetime of the overlay.
// One cached mesh per camera band. No scene objects are created for proxies.
class CivilizationOverlay {
public:
  CivilizationOverlay(const GlobalPlan &, const ContinentalNetwork &);
  // Detail rows follow the canonical region order of RegionalSet::status().
  void draw(Frame &, glm::dvec3 eye, double altitude, unsigned mode,
            std::span<const RegionProgress> detail = {});

private:
  const GlobalPlan &plan_;
  const ContinentalNetwork &network_;
  glm::dvec3 focus_{}, origin_{};
  // Copy only the small set of visible task transitions. The caller mutates
  // its status array in place between frames.
  std::vector<std::tuple<unsigned, Progress, unsigned>> tasks_;
  unsigned layer_{};
  double scale_{};
  std::shared_ptr<const Mesh> mesh_;
};
} // namespace omg::city
