#include "engine/transport/timetable.hpp"
#include <cassert>
namespace omg::transport {
void Line::schedule(double speed) {
  assert(stops.size() >= 2 && edges.empty() && speed > 0);
  for (unsigned i = 0; i < stops.size(); ++i) {
    auto &a = stops[i], &b = stops[(i + 1) % stops.size()];
    double d = distance(a.platform, b.platform);
    if ((kind == Service::B2 || kind == Service::B3) &&
        a.platform.y != b.platform.y) {
      double r = std::abs(a.platform.y);
      d = std::abs(a.platform.x - b.platform.x) + 32. + 3.141592653589793 * r;
    }
    unsigned ticks = unsigned(ceil(60. * (d / speed + speed / 1.32)));
    edges.push_back({a.id, b.id, d, ticks});
    period += dwell + ticks;
  }
}
Id Line::elapsed(Id tick, unsigned vehicle) const {
  return tick + (period - epoch % period) % period + vehicle * (period / fleet);
}
Trip service(const Line &l, Id tick, unsigned vehicle) {
  assert(vehicle < l.fleet && l.period);
  Id elapsed = l.elapsed(tick, vehicle);
  unsigned phase = elapsed % l.period;
  for (unsigned i = 0; i < l.edges.size(); ++i) {
    auto &e = l.edges[i];
    unsigned span = e.ticks + l.dwell;
    if (phase < span) {
      unsigned t = phase > l.dwell ? phase - l.dwell : 0;
      double door = phase >= l.dwell
                        ? 0.
                        : std::min({phase / 54., (l.dwell - phase) / 54., 1.});
      // Trapezoidal speed profile with continuous acceleration and braking
      // distances.
      double u = double(t) / e.ticks;
      double a = .19;
      double s = u < a       ? u * u / (2 * a)
                 : u > 1 - a ? 1 - a - (1 - u) * (1 - u) / (2 * a)
                             : u - a * .5;
      Id run = elapsed / l.period;
      unsigned riders =
          std::min(l.capacity, l.stops[i].demand +
                                   unsigned(city::derive(l.id, run, i) % 7));
      return {i, run, s / (1 - a), door, riders, span - phase};
    }
    phase -= span;
  }
  throw std::logic_error("invalid timetable span");
}
unsigned nextArrival(const Line &l, Id tick, unsigned stop) {
  assert(stop < l.stops.size());
  unsigned at = 54, wait = l.period;
  for (unsigned i = 0; i < stop; ++i)
    at += l.dwell + l.edges[i].ticks;
  for (unsigned i = 0; i < l.fleet; ++i) {
    auto t = service(l, tick, i);
    if (t.leg == stop && t.boarding() && t.load < l.capacity)
      return 0;
    unsigned phase = l.elapsed(tick, i) % l.period;
    unsigned remaining = (at + l.period - phase) % l.period;
    wait = std::min(wait, remaining);
  }
  return wait;
}
} // namespace omg::transport
