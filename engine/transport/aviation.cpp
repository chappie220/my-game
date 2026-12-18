#include "engine/transport/aviation.hpp"
#include <cassert>
#include <numbers>
namespace omg::transport {
namespace {
constexpr double pi = std::numbers::pi;
constexpr V Z{0, 0, 1};
Frame yaw(V p, double angle, double pitch = 0) {
  V x{cos(angle), sin(angle), 0}, y = cross(Z, x);
  return {
      p, {x * cos(pitch) + Z * sin(pitch), y, Z * cos(pitch) - x * sin(pitch)}};
}
} // namespace
Airport Airport::plan(Id key, Id people, unsigned demand) {
  using enum AirportClass;
  auto size = people >= 1500000 && demand >= 18000 ? Hub
              : people >= 100000 && demand >= 1000 ? Regional
                                                   : Local;
  return {city::derive(key, 701), people, size,
          size == Hub        ? 3600.
          : size == Regional ? 3000.
                             : 1400.,
          size == Hub        ? 10u
          : size == Regional ? 3u
                             : 1u};
}
std::optional<double> Airport::floor(Point p, bool access, bool docked) const {
  auto [x, y] = std::pair{p.x, p.y};
  if (y <= -103 && y >= -143 && std::abs(x) < 94)
    return 0.;
  if (y >= -103 && y < -79 && std::abs(x) < 4.6)
    return (y + 103) * AirRoute::floorZ / 24.;
  if (y >= -79 && y < -32 && std::abs(x) < 45.6) {
    if (y < -78.3 && std::abs(x) > 3.7)
      return {};
    if (y > -60 && y < -58.4 && std::abs(x) < 30 && std::abs(x) > 1.14)
      return {};
    if (y > -47 && (!access || std::abs(x - 12) > 1.18))
      return {};
    if (y > -57 && y < -51 && std::abs(x) > 18 && std::abs(x) < 37)
      return {};
    return AirRoute::floorZ;
  }
  if (access && docked && std::abs(x - 12) < 1.15 && y >= -32 && y <= -2.01)
    return AirRoute::floorZ;
  return {};
}
V AirRoute::up(double x, double y) const {
  auto a = x / world.radius, b = y / world.radius;
  return cos(b) * (cos(a) * source + sin(a) * forward) + pole * sin(b);
}
V AirRoute::globe(V p) const {
  return up(p.x, p.y - fieldY - runwayY) * (world.radius + p.z);
}
AirRoute::AirRoute(planet::Definition planet, V origin, Id cityId,
                   Id population)
    : world(planet), source(normalize(origin)), id(city::derive(cityId, 702)),
      aircraft(city::derive(id, 703)),
      harbor(Airport::plan(cityId, population, unsigned(population / 97))),
      alpine(Airport::plan(id, 1850000, 21000)), length(0), ocean(0) {
  // Search geodesics departing the surveyed region. Prefer a long open
  // ocean crossing with low land and sustained hinterland at the far end.
  auto axes = planet::Tangent::at(source).axes;
  double best = 0;
  V selected{};
  for (int i = 0; i < 48; ++i) {
    double theta = i * 2 * pi / 48.;
    forward = cos(theta) * axes[0] + sin(theta) * axes[1];
    pole = cross(source, forward);
    double sea = 0;
    for (double x = 50000; x < 6500000; x += 50000) {
      auto g = planet::sample(world, up(x));
      if (g.water > .65) {
        sea += 50000;
        continue;
      }
      if (x >= 2100000 && sea > 500000 && g.height > 5 && g.height < 600 &&
          std::abs(up(x).y) < .8 &&
          planet::sample(world, up(x + 95000)).height > 5) {
        double score = std::min(sea, 2100000.) - .235 * std::abs(x - 2750000.) -
                       250 * g.height;
        if (score > best) {
          best = score;
          length = x;
          selected = forward;
          ocean = sea;
        }
      }
      sea = 0;
    }
  }
  if (!length || harbor.size == AirportClass::Local)
    throw std::runtime_error("no viable overseas airport pair");
  forward = selected;
  pole = cross(source, forward);
  cruise = unsigned(std::lround((length - 1050 - 2 * 135000) * 60 / 230.));
  landing = liftoff + 2 * climb + cruise;
  duration = landing + 60 * 146;
  for (int i = -15; i <= 15; ++i)
    for (int j = 0; j < 9; ++j) {
      auto key = city::derive(alpine.id, 704, 9 * (i + 15) + j);
      skyline.push_back({i * 87. + 32 * geology::fraction(key), -250. - 110 * j,
                         24 + 147 * geology::fraction(key + 3)});
    }
}
Frame AirRoute::field(bool overseas) const {
  return overseas ? yaw({length, fieldY + 2 * runwayY, 0}, pi)
                  : yaw({0, fieldY, 0}, 0);
}
FlightPose AirRoute::pose(Id tick, bool back) const {
  using enum FlightPhase;
  assert(tick <= duration);
  auto ground = [&](FlightPhase phase, bool destination, V p, double a,
                    double speed, double pitch = 0.) {
    auto anchor = field(destination != back);
    auto f = yaw(p + floorZ * Z, a, pitch);
    f = {anchor.world(f.origin), anchor.axes * f.axes};
    return FlightPose{phase, f, destination ? length : 0., 0., speed, 1.};
  };
  double t = tick / 60.;
  if (!tick)
    return ground(Gate, false, {}, 0, 0);
  if (tick < 60 * 20) {
    double u = t / 20;
    return ground(Pushback, false, {-60 * u * u * (3 - 2 * u), 0, 0}, 0,
                  18 * u * (1 - u));
  }
  if (tick < lineup) {
    double a = (t - 20) / 160., s = a * (1200 + 170 * pi);
    // Tug disconnects after pushback. Taxi via two half turns.
    if (s < 70 * pi) {
      double v = s / 70.;
      return ground(TaxiOut, false, {-60 + 70 * sin(v), 70 - 70 * cos(v), 0}, v,
                    10);
    }
    s -= 70 * pi;
    if (s < 1200)
      return ground(TaxiOut, false, {-60 - s, 140, 0}, pi, 11);
    s -= 1200;
    double v = s / 100.;
    return ground(TaxiOut, false, {-1260 - 100 * sin(v), 240 - 100 * cos(v), 0},
                  pi - v, 11);
  }
  if (tick < liftoff) {
    double u = (t - 180) / 36.;
    return ground(Roll, false, {-1260 + 1260 * u * u, runwayY, 0}, 0, 70 * u,
                  .101 * glm::smoothstep(.91, 1., u));
  }
  if (tick < landing) {
    bool descend = tick >= liftoff + climb + cruise;
    double u = descend ? (landing - tick) / double(climb)
                       : (tick - liftoff) / double(climb);
    bool level = !descend && u >= 1.;

    double v = level ? 230 : 70 + 160 * u;
    double d = level ? std::lerp(135000., length - 136050.,
                                 double(tick - liftoff - climb) / cruise)
                     : 900 * u * (70 + 80 * u);
    double a = level ? 1. : d / 135000.;
    double h = level ? altitude : altitude * a * (.65 + a * (1.7 - 1.35 * a));
    double slope = .08 * (.65 + 3.4 * a - 4.05 * a * a);
    if (descend)
      d = length - 1050 - d;
    double pitch =
        descend ? -.65 * atan(slope) * glm::smoothstep(0., 42., h)
                : atan(slope) + .049 * (1. - glm::smoothstep(0., 165., h));
    double gear =
        1. - glm::smoothstep(descend ? 480. : 35., descend ? 970. : 225., h);
    return {level     ? Cruise
            : descend ? (h < 1450 ? Approach : Descent)
                      : Climb,
            yaw({back ? length - d : d, fieldY + runwayY, h + floorZ},
                back ? pi : 0, pitch),
            d,
            h,
            v,
            gear};
  }
  t = (tick - landing) / 60.;
  if (t < 48)
    return ground(Touchdown, true, {1050 - 70 * t + 35 * t * t / 48., 340, 0},
                  pi, 70 * (1 - t / 48.));
  if (tick == duration)
    return ground(Arrived, true, {}, 0, 0);
  double s = (t - 48) / 98 * (630 + 170 * pi);
  if (s < 170 * pi) {
    double a = s / 170.;
    return ground(TaxiIn, true, {-630 - 170 * sin(a), 170 + 170 * cos(a), 0},
                  pi + a, 12);
  }
  return ground(TaxiIn, true, {s - 170 * pi - 630, 0, 0}, 0, 12);
}
unsigned AirRoute::lod(double h) {
  return h > 7000 ? 8 : h > 1800 ? 10 : h > 350 ? 12 : 14;
}
economy::Cents AirRoute::fare(double meters, unsigned seats) {
  if (meters > 7000000 && seats >= 210)
    return 1500000;
  return meters >= 2000000 && seats >= 120 ? 600000 : 300000;
}
static Frame shuttleLoop(Id t, double length) {
  constexpr Id period = 12000;
  bool back = (t / period) % 2;
  double s = t % period;
  double u = s <= 1200 ? 0. : (s - 1200) / 10800.;
  double d = (length + 10 * pi) * u * u * (3 - 2 * u);
  double a = 0, x = 0, y = d;
  if (d > length) {
    a = (d - length) / 10.;
    y = length + 10 * sin(a);
    x = 10 * (1 - cos(a));
  }
  return yaw({back ? 20 - x : x, back ? length - y : y, 0},
             (back ? -pi / 2 : pi / 2) - a);
}
Frame AirRoute::bus(Id tick) {
  auto f = shuttleLoop(tick, 1630);
  f.origin.y += 90;
  return f;
}
Frame AirRoute::alpineBus(Id tick) const {
  auto loop = shuttleLoop(tick, 1120);
  auto terminal = field(true);
  auto start = yaw({-11., -114., 0.}, -pi / 2);
  return {terminal.world(start.world(loop.origin)),
          terminal.axes * start.axes * loop.axes};
}
bool AirRoute::busOpen(Id t) { return t % 12000 >= 60 && t % 12000 <= 1140; }
bool SkyStream::prepare(const AirRoute &c, const FlightPose &m, bool back,
                        unsigned budget) {
  int last = int(ceil(c.length / pitch)), at = int(m.distance / pitch);
  unsigned level = c.lod(m.altitude);
  int ahead = 2 + int(m.speed * 480 / pitch);
  priorities.clear();
  for (int i = 0; i <= ahead && i + at <= last; ++i)
    priorities.push_back(at + i);
  if (at > 0)
    priorities.push_back(at - 1);
  std::erase_if(pages, [&](auto &it) {
    return it.first < at - 1 || it.first > at + ahead;
  });
  for (int i : priorities) {
    if (!budget)
      break;
    double x = i == last ? c.length : i * pitch;
    if (back)
      x = c.length - x;
    auto p = c.up(x);
    auto tile = planet::locate(p, i == last ? 14 : level);
    auto it = pages.find(i);
    if (it == pages.end() || it->second.tile != tile) {
      pages.insert_or_assign(i, Page{tile, planet::sample(c.world, p), p});
      --budget;
    }
  }
  return pages.contains(at) && pages.contains(std::min(at + 1, last));
}
void Flight::advance(const AirRoute &route, bool ready) {
  if (!running || !ready)
    return;
  if (++tick == route.duration)
    running = false;
}
using namespace employment;
void Pilot::claim(Employment &j, const AirRoute &c, Id leg) {
  if (j.task.active()) {
    if (j.task.owner != Occupation::AirlinePilot ||
        (!relief && j.task.stage != Stage::Rework))
      throw std::logic_error("flight still crewed");
    j.task.pauses = 0;
    if (j.task.stage == Stage::Rework) {
      j.advance(Stage::Clamped);
      j.advance(Stage::Running);
    }
  } else {
    j.switchTo(Occupation::AirlinePilot);
    j.claim(10000);
    j.task.quote.base = AirRoute::fare(c.length, 144);
    j.advance(Stage::Reserved);
    j.advance(Stage::Clamped);
    j.advance(Stage::Running);
  }
  *this = Pilot{leg};
}
void Pilot::handOver(Employment &j) {
  relief = true;
  j.task.pauses = bit(PauseReason::Manual);
}
void Pilot::confirm(const FlightPose &m) {
  using enum FlightPhase;
  if (m.phase == Roll && !(checks & 1) && m.speed >= 58 && m.speed < 70) {
    checks |= 1;
    penalty += unsigned(std::floor(std::abs(m.speed - 65)) * 25);
  } else if (m.phase == Cruise &&
             std::abs(m.altitude - AirRoute::altitude) < 30 &&
             std::abs(m.speed - 230) < 2)
    checks |= 2;
  else if (m.phase == Approach && !(checks & 4) && m.gear == 1 &&
           m.altitude > 120 && m.altitude < 480) {
    checks |= 4;
    penalty += unsigned(std::floor(std::abs(m.altitude - 300)) * 1.2);
  } else if (m.phase == Approach && !(checks & 8) && m.altitude < 22) {
    checks |= 8;
    penalty += unsigned(std::floor(std::abs(m.altitude - 12)) * 20);
  }
}
unsigned Pilot::settle(Employment &j, Id leg) {
  if (assignment != leg || relief || j.task.pauses || !j.task.active())
    return 0;
  j.advance(Stage::AwaitingInspection);
  assignment = 0;
  if (checks != 15 || penalty > 600) {
    j.reject();
    return 0;
  }
  auto q = 10000 - penalty;
  j.accept(q);
  return q;
}
} // namespace omg::transport
