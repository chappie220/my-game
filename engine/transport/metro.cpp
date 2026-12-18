#include "engine/transport/metro.hpp"
#include <numbers>
namespace omg::transport {
Frame Metro::pose(double u) const {
  double y = railY, z = platformZ, dy = 0, dz = 0;
  for (int i = 1; i <= 2; i++) {
    double start = x[i - 1] + 34, end = x[i] - 34;
    if (u <= start || u >= end)
      continue;
    double f = 2 * std::numbers::pi / (end - start), a = f * (u - start);
    double side = i == 1 ? 5. : -5.;
    y += side * (1 - cos(a));
    z -= 1.45 * (1 - cos(a));
    dy = side * f * sin(a);
    dz = -1.45 * f * sin(a);
  }
  auto t = normalize(V(1, dy, dz)), n = normalize(V(-dy, 1, 0));
  return {{u, y, z}, {t, n, cross(t, n)}};
}
unsigned Metro::nearest(double u) const {
  return std::min_element(x.begin(), x.end(),
                          [&](double a, double b) {
                            return std::abs(a - u) < std::abs(b - u);
                          }) -
         x.begin();
}
void Metro::reserve(underground::Index &index, Id parent, V gateway) const {
  using namespace underground;
  auto world = [&](V p) { return gateway + V(-p.x, -p.y, p.z); };
  // Stations and swept tunnel envelopes meet only at matching portals.
  for (int i = 0; i < 5; i++) {
    bool hall = i % 2 == 0;
    double start = hall ? x[i / 2] - 34 : x[i / 2] + 34,
           end = hall ? x[i / 2] + 34 : x[i / 2 + 1] - 34;
    auto purpose = hall ? Purpose::Station : Purpose::Metro;
    auto other = hall ? Purpose::Metro : Purpose::Station;
    Reservation r{city::derive(parent, 581, i),
                  parent,
                  purpose,
                  {world({end, 83, -18}),
                   world({start, hall ? 14. : 53., hall ? 4.6 : -7.})},
                  .45,
                  4,
                  {},
                  {}};
    for (double u : {start, end})
      r.ports.push_back({world({u, railY, platformZ}), other});
    if (!index.reserve(r))
      throw std::runtime_error("metro reservation occupied");
  }
}
std::optional<double> Metro::ground(Point p, bool paid, double current) const {
  auto dx = std::abs(p.x - x[nearest(p.x)]), y = p.y;
  if (y < 15 || y > 83 || dx > 34)
    return 0.;
  if (y < 27) {
    if (dx < 1.92)
      return -floor((y - 15) * 3.) / 6.;
    if (dx < 4.52)
      return {};
    return 0.;
  }
  if (current > -.35)
    return 0.;
  if (y >= 57 && current < -11.6) {
    if (y > 66.18 || dx > 25.6)
      return {};
    for (double post : {6.75, 13.95, 21.15})
      if (std::abs(dx - post) < 1.53 && y < 59.9)
        return {};
    if (dx < 2.22 && y < 57.22 && dx > 1.92)
      return {};
    return platformZ;
  }
  if (dx >= 4.52)
    return {};
  if (y < 45) {
    if (dx > 3.98)
      return {};
    if (y > 34.25 && y < 36.1 &&
        (!paid || std::abs(std::remainder(dx, 1.58)) > .464))
      return {};
    if (y > 30 && y < 33.5 && dx > 3.)
      return {};
    return -6.;
  }
  if (y < 57) {
    if (dx > 1.92)
      return {};
    return -6. - floor((y - 45) * 3.) / 6.;
  }
  return {};
}
} // namespace omg::transport
