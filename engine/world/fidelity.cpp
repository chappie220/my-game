#include "engine/world/fidelity.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
namespace omg::world {
void Controller::observe(double seconds) {
  assert(std::isfinite(seconds) && seconds >= 0);
  if (seconds > .033)
    pressure = std::max(.62, pressure - .04);
  else if (seconds < .019)
    pressure = std::min(1., pressure + .015);
}
Budget Controller::budget() const {
  auto b = budgets[unsigned(quality)];
  b.detail *= pressure;
  b.range *= pressure;
  b.shadow *= pressure;
  return b;
}
Fidelity Controller::select(double meters, double cosine, double speed) const {
  assert(std::isfinite(meters) && meters >= 0 && std::isfinite(cosine) &&
         std::isfinite(speed));
  if (meters <= 50)
    return Fidelity::Local;
  double scale = budget().detail * (cosine < 0 ? .78 : 1.);
  // Look ahead up to five seconds along the view direction.
  double ahead = std::min(1170., std::abs(speed) * 5) * std::max(0., cosine);
  if (meters <= 300. * scale + ahead)
    return Fidelity::Street;
  if (meters <= 2000. * scale + ahead)
    return Fidelity::District;
  if (meters <= 20000. * scale + ahead)
    return Fidelity::Region;
  return Fidelity::Distant;
}
} // namespace omg::world
