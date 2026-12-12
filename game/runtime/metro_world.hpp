#pragma once

#include "engine/persistence/planet_state.hpp"
#include "game/runtime/metro_display.hpp"

namespace omg::city::metro {
// A chart may straddle multiple planetary regions. Keep its identity until
// the eye leaves the whole catchment, independent of terrain tile residency.
class WorldLayer {
public:
  WorldLayer(ResourceManager &, std::shared_ptr<const GlobalPlan>);
  const Place *select(const planet::Expedition &,
                      std::optional<Id> landing) const;
  bool update(const Place *, planet::Expedition &, double seconds, bool landing,
              size_t regionalPages);
  double elevation(glm::dvec3 up, double fallback) const;
  bool draw(Frame &, glm::dvec3 eye, double altitude);
  float opacity() const { return opacity_; }

private:
  ResourceManager &catalog_;
  std::shared_ptr<const GlobalPlan> world_;
  std::vector<const Place *> sites_;
  const Place *site_{};
  const CityModel *city_{};
  std::optional<Display> display_;
  double seconds_{}, warmth_{}, radius_{}, reach_{};
  float opacity_{};
  double reach(const Place &) const;
};
} // namespace omg::city::metro
