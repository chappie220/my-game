#include "engine/underground/laboratory.hpp"
#include <algorithm>
namespace omg::underground {
Spectrum scan(Id order, bool biased) {
  Spectrum result;
  for (unsigned i = 0; i < result.channels.size(); i++) {
    auto error = int(geology::mix(order * 11 + i) % 31) - 15;
    result.channels[i] = 1000 + error + (biased ? 90 : 0);
  }
  return result;
}
int Spectrum::peakError() const {
  int peak = 0;
  for (int sample : channels)
    peak = std::max(peak, std::abs(sample - 1000));
  return peak;
}
Laboratory::Laboratory(double h)
    : slabs{2 * h, h, 0, -h, -2 * h, -4.5 * h, -5.5 * h, -6.5 * h} {}
bool Laboratory::cabin(Point p) const {
  return std::abs(p.x) < 1.32 && p.y >= 7.9 && p.y < 10.57;
}
std::optional<double> Laboratory::ground(Point p, const Lift &lift) const {
  double x = p.x, y = p.y;
  if (std::abs(x) > 12.62 || y > 22.5 ||
      (y < .31 && (std::abs(x) > 1.39 || lift.level != 0)))
    return {};
  if (cabin(p))
    return lift.height;
  if (lift.moving() || (y >= 7.9 && y < 11.2 && std::abs(x) < 1.88))
    return {};
  if (lift.level <= 0 && x < -6.1) {
    if (x < -11.85 || y > 20.5)
      return {};
    if (y >= 4 && y < 15) {
      int base = x < -9.5 ? 0 : -1;
      if (std::abs(x - (-10.5 - 2. * base)) > .73 ||
          (lift.level != base && lift.level != base - 1))
        return {};
      return std::lerp(z(base), z(base - 1),
                       std::floor((y - 4) * 28 / 11. + .5) / 28.);
    }
    return z(lift.level);
  }
  if ((lift.level == 1 || lift.level == 2) && std::abs(x) > .92 &&
      (std::abs(y - 11.82) < .33 || std::abs(y - 14.44) < .33))
    return {};
  if (lift.level == 5 && y > 21.15)
    return {};
  if (lift.level == 3 && std::abs(x) < 3.1 && y > 14)
    return {};
  if (lift.level == 4 && x > 2.78 && std::abs(y - 5.85) < .5)
    return {};
  if (lift.level == 4 && y > 5 && std::abs(x) > 3.88)
    return {};
  if (lift.level <= 0 && x < -4.05 && (y <= 3.21 || y >= 19.9))
    return z(lift.level);
  if (lift.level == 4 && x < -1.36 && std::abs(y - 5.8) < .91)
    return {};
  if (lift.level <= 0 || lift.level == 2)
    if (std::abs(x) > 3.28 && y > 3.21 && y < 19.9)
      return {};
  if (std::abs(x) > 4.05 && y > 3.2)
    return {};
  return z(lift.level);
}
void Lift::tick() {
  if (!moving())
    return;
  double end = Laboratory().z(target);
  height += std::clamp(end - height, -.049, .049);
  if (std::abs(height - end) < 1.e-8) {
    height = end;
    level = target;
  }
}
} // namespace omg::underground
