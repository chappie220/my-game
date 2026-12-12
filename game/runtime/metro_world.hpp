#pragma once

#include "game/runtime/metro_display.hpp"
#include "game/runtime/planet_flight.hpp"

namespace omg::city::metro {
// Inclusion depends only on stable planning inputs. Loading a smaller
// measured chart must never move the request threshold under the camera.
struct Catchment {
  double radius;
  explicit Catchment(double urban)
      : radius(std::clamp(2.2 * std::sqrt(urban) + 6000., 22000., 110000.)) {}
  double priority(double distance, double altitude, bool resident) const {
    if (altitude >= (resident ? 80000. : 72000.))
      return 1.;
    return distance / radius * (resident ? .91 : 1.);
  }
};

// A chart may straddle multiple planetary regions. Keep its identity until
// the eye leaves the whole catchment, independent of terrain tile residency.
class WorldLayer {
public:
  WorldLayer(ResourceManager &, std::shared_ptr<const GlobalPlan>,
             bool interactive);
  const Place *select(const planet::FlightPose &,
                      std::optional<Id> landing) const;
  bool update(const Place *, const planet::FlightPose &, double seconds,
              bool immediate, size_t regionalPages);
  std::optional<std::pair<glm::dvec3, double>> destination() const;
  void retry(Id place);
  double elevation(glm::dvec3 up, double fallback) const;
  bool draw(Frame &, glm::dvec3 eye, double altitude);
  float opacity() const { return opacity_; }

private:
  ResourceManager &catalog_;
  std::shared_ptr<const GlobalPlan> world_;
  std::vector<const Place *> sites_;
  const Place *site_{};
  std::shared_ptr<const CityModel> city_;
  std::vector<unsigned> cover_;
  size_t staged_{};
  bool interactive_{}, departing_{};
  std::optional<Display> display_;
  double seconds_{}, warmth_{}, radius_{}, reach_{};
  float opacity_{};
  Catchment catchment(const Place &) const;
  void visibility(const planet::FlightPose &);
  void warmup(Frame &, double altitude);
};
} // namespace omg::city::metro
