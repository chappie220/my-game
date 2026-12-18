#include "engine/transport/intercity.hpp"
#include "engine/industry/supply_chain.hpp"
#include <cassert>
#include <numbers>
namespace omg::transport {
using namespace employment;
namespace {
constexpr double pi = std::numbers::pi;
constexpr V up{0, 0, 1};
Frame tangent(V p, V d) {
  auto f = normalize(d), s = normalize(cross(up, f));
  return {p, {f, s, cross(f, s)}};
}
} // namespace
Diagram::Diagram(Train type) : dwell(type == Train::G101 ? 3300 : 2100) {
  ramps.push_back({0, 0, 0, 0});
  auto add = [&](double at, double kmh) {
    auto &r = ramps.back();
    double v = kmh / 3.6, dt = 2 * (at - r.at) / (v + r.speed);
    r.acceleration = (v - r.speed) / dt;
    ramps.push_back({at, v, r.start + dt, 0});
  };
  if (type == Train::G101) {
    // Symmetric speed envelope keeps both directions clear of the bore limit.
    add(900, 144);
    add(4544, 300);
    add(5632, 300);
    add(7424, 240);
    add(9472, 240);
    add(11264, 300);
    add(13312, 300);
    add(15104, 240);
    add(17152, 240);
    add(18944, 300);
    add(20032, 300);
    add(23676, 144);
  } else {
    double v = type == Train::K201 ? 144 : 100;
    add(1900, v);
    add(runLength - 1900, v);
  }
  add(runLength, 0);
  travel = unsigned(std::ceil(ramps.back().start * 60));
  if (type != Train::G101) {
    const unsigned headway = type == Train::K201 ? 43800 : 65700;
    if (travel + 144 > headway)
      throw std::logic_error("rail diagram has no time for door cycle");
    dwell = headway - travel;
  }
}
Movement Diagram::position(Id tick, double fraction) const {
  unsigned span = travel + dwell, phase = tick % span;
  bool back = (tick / span) % 2;
  double sec = phase >= dwell ? (phase - dwell + fraction) / 60. : 0.;
  auto &r = *(std::ranges::upper_bound(ramps, sec, {}, &Ramp::start) - 1);
  double t = sec - r.start, d = r.at + t * (r.speed + .5 * t * r.acceleration);
  double door =
      phase < dwell ? std::min({1., phase / 72., (dwell - phase) / 72.}) : 0.;
  return {back ? runLength - d : d,
          (back ? -1. : 1.) * (r.speed + t * r.acceleration),
          door,
          back,
          span - phase,
          tick / span};
}
Corridor::Corridor(Id key, double x, underground::Index &index)
    : seed(city::derive(key, 606)), start(x),
      amplitude(255. + geology::fraction(seed) * 98.) {
  for (int i = 0; i < 2; i++) {
    // Conservative sweep of each pair of tracks, in the same survey frame
    // as the M3 reservations. The two portals are independent.
    double yc = platformY - (i ? 35. : 2.6);
    auto p = V(-279 - start - boreEnd, 26 - yc - 10, -5),
         q = V(-279 - start - boreStart, 26 - yc + 10, 58);
    underground::Reservation r{city::derive(seed, 607, i),
                               seed,
                               underground::Purpose::Rail,
                               {p, q},
                               1.,
                               2,
                               {},
                               {}};
    if (!index.reserve(r))
      throw std::runtime_error("regional rail tunnel unavailable");
  }
}
Frame Corridor::path(double u, unsigned lane) const {
  // Straight station throats. Two smooth reverse curves across the farm valley.
  double y = platformY, z = 0, dy = 0, dz = 0;
  auto hump = [&](double a, double b, double h, double &v, double &slope) {
    if (u <= a || u >= b)
      return;
    double f = 2 * pi / (b - a), t = (u - a) * f;
    v += .5 * h * (1 - cos(t));
    slope += .5 * h * f * sin(t);
  };
  hump(7680, 15104, amplitude, y, dy);
  hump(17408, 21760, -.41 * amplitude, y, dy);
  hump(6656, 22528, 43, z, dz);
  if (lane == 1)
    y -= separation;
  if (lane == 2)
    y -= 30.;
  if (lane == 3)
    y -= 40.;
  return tangent({start + u, y, z}, {1, dy, dz});
}
Section Corridor::section(double u) const {
  return {u, {path(u, 0), path(u, 1), path(u, 2), path(u, 3)}, tunnel(u)};
}
Frame Corridor::car(Train k, const Movement &m, double offset) const {
  double u = m.station + offset;
  if (k != Train::G101)
    return path(u, k == Train::K201 ? 2 : 3);
  auto f = path(u, 0);
  if (!m.returning)
    return f;
  // The return service takes the facing crossover after clearing the platform.
  double d = std::min(u, runLength - u);
  if (d >= 760)
    return path(u, 1);
  if (d <= 120)
    return f;
  double t = (d - 120) / 640;
  return tangent(
      f.origin - V(0, separation * t * t * (3 - 2 * t), 0),
      {1, (u < runLength / 2 ? -1 : 1) * separation * 6 * t * (1 - t) / 640,
       0});
}
Frame Corridor::shuttle(Id tick) const {
  // Stadium loop serving the waterside plaza and the office district.
  constexpr unsigned dwell = 960, travel = 3900;
  bool back = (tick / (dwell + travel)) % 2;
  unsigned phase = tick % (dwell + travel);
  double t = phase < dwell ? 0. : (phase - dwell) / double(travel);
  double s = t * t * (3 - 2 * t) * (392 + 10 * pi);
  double x = s, y = 0, a = 0;
  if (s > 376 && s < 376 + 10 * pi) {
    a = (s - 376) / 10;
    x = 376 + 10 * sin(a);
    y = 10 * (1 - cos(a));
  } else if (s >= 376 + 10 * pi) {
    a = pi;
    x = 752 + 10 * pi - s;
    y = 20;
  }
  double sign = back ? -1 : 1;
  return tangent({end() + (back ? 360. : 0.) + x * sign,
                  platformY + (back ? 66 : 46) + y * sign, 0},
                 {sign * cos(a), sign * sin(a), 0});
}
Id Corridor::vehicle(Train k) const {
  return city::derive(seed, 608, unsigned(k));
}
unsigned Corridor::limit(double u) {
  double d = std::min(u, runLength - u);
  return d < 900 ? 144 : d >= 7424 && d <= 9472 ? 240 : 300;
}
Aspect Corridor::signal(double u, double occupied, bool shutdown) {
  int d = std::abs(block(u) - block(occupied));
  return shutdown || !d ? Aspect::Stop
         : d == 1       ? Aspect::Approach
                        : Aspect::Clear;
}
Aspect Corridor::cabSignal(const Movement &m, bool shutdown) const {
  // After reversing the platform route, interlock the departure for five
  // seconds while the train clears its old block and the points lock.
  if (m.remaining > express.travel + express.dwell - 300)
    return Aspect::Stop;
  return signal(m.station + (m.returning ? -1152 : 1152), m.station, shutdown);
}
bool Cargo::deliver(Id id) {
  if (!id || id > waybill)
    throw std::logic_error("unknown F2 waybill");
  if (id <= received)
    return false;
  harborStock += load;
  load = 0;
  received = id;
  return true;
}
void Cargo::advance(industry::SupplyChain &c, const Diagram &plan,
                    bool blocked) {
  if (blocked)
    return;
  // Reserve finished mill output at the export siding before trucks
  // collect the remainder. The six wagons are immutable once dispatched.
  auto &steel = c.stock[unsigned(economy::Good::Steel)];
  if (tick && staged < 6 && steel.finished) {
    unsigned amount = std::min(steel.finished, 6u - staged);
    steel.finished -= amount;
    steel.delivered += amount;
    staged += amount;
  }
  auto train = plan.position(tick++);
  if (train.remaining != plan.dwell + plan.travel)
    return;
  if (train.returning) {
    if (load)
      deliver(waybill);
    return;
  }
  unsigned count = std::min(6u - staged, steel.available / 2);
  if (!(count + staged))
    return;
  for (unsigned i = 0; i < count; i++)
    if (!c.issue(economy::Good::Steel))
      throw std::logic_error("missing F2 stock");
  ++waybill;
  load = count + staged;
  staged = 0;
  exported += load;
}
bool Run::driving(const Employment &j) const {
  return j.task.owner == Occupation::HsrDriver && j.task.active();
}
void Run::claim(Employment &j, const Movement &m) {
  if (!m.open() || !j.switchTo(Occupation::HsrDriver))
    throw std::logic_error("invalid G101 sign-on");
  j.claim(10000);
  j.advance(Stage::Reserved);
  j.advance(Stage::Clamped);
  j.advance(Stage::Running);
  returning = m.returning;
  authorized = limited = automaticStop = violation = manualStop = false;
  error = 0;
}
void Run::relieve(Employment &j) {
  authorized = manualStop = false;
  j.task.pauses = bit(PauseReason::Manual);
}
void Run::resume(Employment &j, const Movement &m) {
  if (!m.open())
    throw std::logic_error("resume outside terminal");
  if (j.task.stage == Stage::Rework) {
    j.advance(Stage::Clamped);
    j.advance(Stage::Running);
  }
  j.task.pauses = 0;
  authorized = limited = automaticStop = violation = manualStop = false;
  error = 0;
  returning = m.returning;
}
void Run::dispatch(const Movement &m, bool red) {
  if (!m.open() || returning != m.returning)
    throw std::logic_error("G101 dispatch outside berth");
  if (red) {
    violation = true;
    return;
  }
  authorized = true;
}
void Run::brake(const Movement &m) {
  if (!authorized || m.returning != returning)
    return;
  double left = runLength - m.progress();
  if (left < 15) {
    manualStop = true;
    error = left;
  } else if (left < 5400)
    automaticStop = true;
  limited = true;
}
Movement Run::motion(const Diagram &route) const {
  auto m = route.position(tick, fraction);
  m.velocity =
      manualStop ? 0.
                 : std::copysign(std::min(std::abs(m.velocity), governor / 3.6),
                                 m.velocity);
  return m;
}
void Run::step(Employment &j, const Diagram &route, bool red, bool ready) {
  if (red || !ready)
    return;
  auto m = route.position(tick, fraction);
  bool active = driving(j) && !j.task.pauses && j.task.stage == Stage::Running;
  if (active) {
    if (!authorized || manualStop) {
      if (!authorized && m.remaining > route.travel + route.dwell - 300)
        ++tick;
      return;
    }
    if (m.returning != returning) {
      if (!m.open())
        ++tick;
      return;
    }
    // ATP forces a restricted profile even if the driver missed the board.
    if (Corridor::limit(m.station) == 240 && !limited)
      violation = true;
    if (m.remaining == 1 && !automaticStop)
      violation = true;
  }
  // The driver's service restriction changes elapsed time, never the
  // geometric chainage or the more restrictive ATP envelope.
  governor = active && limited ? std::max(240., governor - .06)
                               : std::min(300., governor + .06);
  if (m.velocity == 0.)
    fraction = 0.;
  if (std::abs(m.velocity) * 3.6 > governor) {
    fraction += governor / (std::abs(m.velocity) * 3.6);
    if (fraction < 1.)
      return;
    fraction -= 1.;
  }
  ++tick;
}
unsigned Run::handoff(Employment &j, const Movement &m) {
  if (!driving(j) || j.task.pauses || !authorized ||
      (!manualStop && (!m.open() || m.returning == returning)))
    return 0;
  j.advance(Stage::AwaitingInspection);
  authorized = false;
  if (violation || error > 1.) {
    j.reject();
    manualStop = false;
    return 0;
  }
  unsigned quality = 10000 - unsigned(std::lround(500 * error));
  j.accept(quality);
  manualStop = false;
  return quality;
}
Movement Journey::motion(const Corridor &c, Train k, Id clock) const {
  switch (k) {
  case Train::G101:
    return duty.motion(c.express);
  case Train::K201:
    return c.local.position(clock - localDelay + 21710);
  case Train::F2:
    return c.goods.position(freight.tick);
  default:
    throw std::logic_error("not a train diagram");
  }
}
Frame Journey::frame(const Corridor &c, Id tick) const {
  if (aboard == Train::Shuttle)
    return c.shuttle(tick);
  auto m = motion(c, aboard, tick);
  double center = coachAt(local.x),
         joint = carPitch * std::round(local.x / carPitch);
  if (std::abs(local.x - joint) >= .49)
    return c.car(aboard, m, center);
  // The articulated floor interpolates between the two car ends. Use
  // the interpolated tangent for yaw as the player crosses the joint.
  auto a = c.car(aboard, m, joint - 12.), b = c.car(aboard, m, joint + 12.);
  double t = glm::smoothstep(-.49, .49, local.x - joint);
  auto floor = tangent(glm::mix(a.world({local.x - joint + 12., 0, 0}),
                                b.world({local.x - joint - 12., 0, 0}), t),
                       glm::mix(a.axes[0], b.axes[0], t));
  floor.origin -= (local.x - center) * floor.axes[0];
  return floor;
}
bool Journey::clear(Point p) const {
  if (aboard == Train::Shuttle)
    return cabinClear(p);
  return std::abs(p.x) < 37.65 &&
         (std::abs(p.y) < .315 || (door(p.x) && std::abs(p.y) < 1.424));
}
} // namespace omg::transport
