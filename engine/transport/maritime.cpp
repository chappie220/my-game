#include "engine/transport/maritime.hpp"
#include <numbers>
namespace omg::transport {
namespace {
constexpr double pi = std::numbers::pi;
}
double Seaway::height(Point p, double t) {
  double h = level;
  for (auto wave : {V(38., .2, .116), V(22., -.875, .073), V(11.6, 1.04, .043),
                    V(6.2, -.2, .018)}) {
    double k = 2 * pi / wave.x, azimuth = wave.y, amplitude = wave.z;
    h += amplitude * sin(k * dot(p, Point(cos(azimuth), sin(azimuth))) -
                         sqrt(9.81 * k) * t);
  }
  return h;
}
Frame Seaway::ferry(Id clock) {
  bool back = (clock / leg) % 2;
  auto phase = clock % leg;
  double u = phase < dwell ? 0. : (phase - dwell) / double(sail);
  double t = u * u * (3 - 2 * u), d = back ? 1. - t : t;
  Point p{shore + 39.16 + (island - shore - 78.32) * d,
          berth + 66 * pow(sin(pi * d), 2)};
  double angle = atan2(66 * pi * sin(2 * pi * d), island - shore - 78.32);
  Point a(cos(angle), sin(angle)), b(-a.y, a.x);
  auto wave = [&](Point q) { return height(q, clock / 60.); };
  double fore = wave(p + a * 16.), aft = wave(p - a * 16.),
         port = wave(p + b * 4.), starboard = wave(p - b * 4.);
  auto x = normalize(V(a, (fore - aft) / 32)),
       up = normalize(cross(x, V(b, (port - starboard) / 8)));
  return {{p, (fore + aft + port + starboard) * .25 + 2.4},
          {x, cross(up, x), up}};
}
double Seaway::spur(double x) {
  return -40 - 25 * glm::smoothstep(102., 426., x);
}
std::optional<double> Seaway::pier(Point p) {
  if (p.x > shore && p.x <= shore + 21 && std::abs(p.y - berth) < 1.41)
    return 0.;
  if (p.x >= island - 21 && p.x < island && std::abs(p.y - berth) < 1.41)
    return 0.;
  if (p.x >= island && p.x < island + 103 && std::abs(p.y - berth) < 54)
    return 0.;
  return {};
}
bool Shipping::load(Cargo &cargo) {
  if (tons || elapsed || !cargo.harborStock)
    return false;
  tons = unsigned(std::min<Id>(12, cargo.harborStock));
  cargo.harborStock -= tons;
  ++bill;
  return true;
}
bool Shipping::unload(const AirRoute &route, Id key) {
  if (!key || key > bill)
    throw std::logic_error("unknown C1 bill");
  if (key <= received || elapsed < span(route))
    return false;
  delivered += tons;
  tons = 0;
  received = key;
  return true;
}
void Shipping::advance(const AirRoute &route, Id steps, bool blocked) {
  if (blocked || (!tons && !elapsed))
    return;
  auto oneWay = span(route);
  elapsed += steps;
  if (tons && elapsed >= oneWay)
    unload(route, bill);
  if (elapsed >= 2 * oneWay)
    elapsed = 0;
}
double Shipping::distance(const AirRoute &r) const {
  auto durationTicks = duration(r);
  auto leg = span(r);
  double d = elapsed % leg < handling
                 ? 0.
                 : double(elapsed % leg - handling) / durationTicks;
  return r.length * (elapsed < leg ? d : 1 - d);
}
Frame Shipping::pose(const AirRoute &r, Id clock) const {
  // Tugs warp the vessel off the quay and turn it in the basin. Keep
  // the deep-water channel south of both W1 and the island breakwater.
  auto d = distance(r), to = r.length - d;
  auto offshore = glm::smoothstep(0., 640., d);
  auto arrive = glm::smoothstep(0., 1250., to);
  auto across = glm::smoothstep(r.length - 16000., r.length - 1800., d);
  double y = std::lerp(-128. - 352. * offshore,
                       AirRoute::fieldY + 2 * AirRoute::runwayY + 854., across);
  double x = 795. + (r.length - 2833.) * d / r.length;
  double yaw = std::lerp(0., pi / 2, 1. - glm::smoothstep(107., 391., d)) -
               std::lerp(0., pi / 2, 1. - arrive);
  if (elapsed >= span(r))
    yaw += pi * glm::smoothstep(0., 420., to) * glm::smoothstep(0., 420., d);
  V forward{cos(yaw), sin(yaw), 0};
  return {{x, y, Seaway::height({x, y}, clock / 60.)},
          {forward, V(-forward.y, forward.x, 0), V(0, 0, 1)}};
}
Frame Voyage::frame(const AirRoute &route, Id tick) const {
  switch (mode) {
  case Carrier::Aircraft:
    return route.pose(flight.tick, flight.returning()).body;
  case Carrier::AlpineBus:
    return route.alpineBus(tick);
  case Carrier::Bus:
    return route.bus(tick);
  case Carrier::Ferry:
    return Seaway::ferry(tick);
  default:
    throw std::logic_error("no flight or vessel frame on foot");
  }
}
Id Voyage::identity(const AirRoute &r) const {
  switch (mode) {
  case Carrier::Aircraft:
    return r.aircraft;
  case Carrier::AlpineBus:
    return city::derive(r.id, 707);
  case Carrier::Bus:
    return city::derive(r.id, 705);
  case Carrier::Ferry:
    return city::derive(r.id, 706);
  default:
    throw std::logic_error("no carrier on foot");
  }
}
bool Voyage::clear(Point p) const {
  switch (mode) {
  case Carrier::AlpineBus:
  case Carrier::Bus:
    return cabinClear(p);
  case Carrier::Aircraft:
    return (std::abs(p.y) < .291 && p.x > -12.24 && p.x < 13.58) ||
           (std::abs(p.x - 12) < .576 && p.y > -1.96 && p.y < 1.6);
  case Carrier::Ferry:
    return std::abs(p.x) < 17.95 &&
           std::abs(p.y) < 4.48 * (1. - (p.x > 0 ? .988 : .517) *
                                            pow(std::abs(p.x) / 18.1, 4.)) &&
           !(p.x > 12.5 && p.x < 15.75 &&
             std::abs(std::abs(p.y) - 1.87) < .83) &&
           (std::abs(p.y) < .741 || std::abs(p.y) > 3.69 ||
            std::abs(p.x) > 12.45);
  default:
    throw std::logic_error("no cabin on foot");
  }
}
} // namespace omg::transport
