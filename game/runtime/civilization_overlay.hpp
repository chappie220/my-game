#pragma once
#include "engine/renderer/frame.hpp"
#include "engine/settlement/access.hpp"

namespace omg::city {
// The caller owns both immutable publications for the lifetime of the overlay.
// One cached mesh per camera band. No scene objects are created for proxies.
class CivilizationOverlay {
public:
  CivilizationOverlay(const GlobalPlan &, const AccessNetwork &);
  void draw(Frame &, glm::dvec3 eye, double altitude, unsigned mode);

private:
  const GlobalPlan &plan_;
  const AccessNetwork &network_;
  glm::dvec3 focus_{}, origin_{};
  unsigned layer_{};
  double scale_{};
  std::shared_ptr<const Mesh> mesh_;
};
} // namespace omg::city
