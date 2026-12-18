#include "game/industrial/commute.hpp"
#include <numbers>
namespace omg::industrial {
using namespace transport;
using Command::Abandon;
using Command::Career;
using Command::Pause;
using Command::Use;
using enum Service;
transport::Frame Commute::cityFrame() const {
  auto &f = campus.source.frame;
  return {f.world({network.gateway, 0}), {-f.axes[0], -f.axes[1], f.axes[2]}};
}
Trip Commute::trip(Service k, unsigned i) const {
  auto &s = state();
  return service(network.line(k), s.mobility.elapsed(k, s.tick), i);
}
transport::Frame Commute::attachment(const planet::IndustrialState &s) const {
  auto &m = s.mobility;
  auto &a = m.ride;
  auto f = cityFrame();
  auto local = network.vehicle(
      a.line,
      service(network.line(a.line), m.elapsed(a.line, s.tick), a.vehicle),
      a.car);
  return {f.world(local.origin), f.axes * local.axes};
}
void Commute::transitStep() {
  auto &s = state();
  auto &m = s.mobility;
  auto &a = m.ride;
  auto &j = s.line.jobs;
  auto &d = m.duty;
  if (!s.voyage.aboard() && s.journey.aboard == Train::None && !a.aboard() &&
      downtown() && depth() > -.1) {
    for (auto l : {B2, B3}) {
      for (unsigned i = 0; i < 2; i++) {
        auto f = network.vehicle(l, trip(l, i));
        auto p = f.local(V(urban(), 0));
        if (std::abs(p.y) < halfWidth + .21 && p.x > halfLength &&
            p.x < halfLength + .49) {
          ++(l == B2 ? m.delay2 : m.delay3);
          break;
        }
      }
    }
  }
  // At a staffed stop the scheduled departure waits for clearance or relief.
  bool held = false;
  if (a.aboard() && employment::driver(j.task.owner) && j.task.active() &&
      !j.task.pauses && !d.dispatched) {
    auto now = trip(a.line, a.vehicle);
    if (now.leg == (d.start + d.legs) % 4 &&
        now.until == network.line(a.line).edges[now.leg].ticks + 64) {
      if (a.line == Metro)
        held = true;
      else
        ++(a.line == B2 ? m.delay2 : m.delay3);
    }
  }
  if (s.controls.shutdown || held)
    ++m.delayM;
  if (a.aboard() && d.dispatched) {
    auto now = trip(a.line, a.vehicle);
    // Missing a staffed stop releases the controls to the relief operator.
    if (now.leg != (d.start + d.legs) % 4 &&
        now.until <= network.line(a.line).edges[now.leg].ticks + 54)
      d.relieve(j);
  }
  s.chain.rail.advance(s.chain, network.line(Freight),
                       s.controls.freightCut || s.controls.shutdown);
}
void Commute::transitAction(Command cmd) {
  auto &s = state();
  auto &m = s.mobility;
  auto &a = m.ride;
  auto &j = s.line.jobs;
  auto &d = m.duty;
  auto q = urban();
  if (cmd == Command::Offset && !a.aboard()) {
    mapOpen = !mapOpen;
    return;
  }
  if (a.aboard()) {
    auto now = trip(a.line, a.vehicle);
    bool driving = j.task.active() && employment::driver(j.task.owner);
    if (cmd == Career) {
      if (j.task.active() || !now.boarding() || now.leg % 2) {
        notice = "SIGN ON AT TERMINAL";
        return;
      }
      d.begin(j, a.line, now.leg);
      notice = "DUTY OPEN / E AUTHORIZE";
      return;
    }
    if (driving) {
      if (cmd == Pause) {
        if (j.task.pauses) {
          j.task.pauses = 0;
          notice = "RESUME AT ASSIGNED STOP";
        } else {
          d.relieve(j);
          notice = "NPC RELIEF / NO PAY";
        }
      } else if (cmd == Abandon) {
        d.dispatched = false;
        j.advance(employment::Stage::Abandoned);
        j.task.pauses = 0;
        notice = "DUTY RELEASED";
      } else if (cmd == Use) {
        notice = d.confirm(j, now);
        if (j.task.stage == employment::Stage::Settled && !slot_.empty())
          save();
      }
      return;
    }
    if (cmd != Use)
      return;
    double door = a.line == Metro ? std::copysign(4., a.local.x) : doorX;
    if (!now.boarding() || std::abs(a.local.x - door) > .45 ||
        (a.line == Metro && a.local.y > -.43)) {
      notice = "WAIT AT OPEN DOOR";
      return;
    }
    auto f = attachment(s);
    auto dest = network.stop(a.line, now.leg);
    if (a.line == Metro)
      dest.x += a.car * coach + door - metroDoor;
    s.feet = cityFrame().world(V(dest, a.line == Metro ? platformZ : .105));
    s.yaw += atan2(f.axes[0].y, f.axes[0].x);
    a = {};
    notice = "ALIGHTED";
    return;
  }
  if (cmd == Command::Part && std::abs(q.y) < 15.) {
    m.card = 10000;
    notice = "MUNICIPAL PASS RENEWED";
    return;
  }
  if (cmd != Use)
    return;
  if (depth() < -4 && depth() > -8 && std::abs(q.y - 35) < 3.) {
    if (!m.paid) {
      auto cost = network.line(Metro).fareCents;
      if (m.card < cost) {
        notice = "INSUFFICIENT TRANSIT CREDIT";
        return;
      }
      m.card -= cost;
      m.paid = true;
    }
    notice = "GATE RELEASED";
    return;
  }
  for (auto l : {B2, B3, Metro}) {
    const auto &line = network.line(l);
    if ((l == Metro) != (depth() < -11.8))
      continue;
    for (unsigned i = 0; i < line.fleet; i++) {
      auto t = trip(l, i);
      auto target = network.stop(l, t.leg);
      double offset = 0;
      int car = 0;
      if (l == Metro) {
        auto center = target.x - metroDoor;
        offset = *std::ranges::min_element(doorways, {}, [&](double dx) {
          return std::abs(center + dx - q.x);
        });
        car = offset < 0 ? -1 : 1;
        target.x = center + offset;
      }
      if (distance(q, target) > .81 || !t.boarding())
        continue;
      auto access = admission(line, t, l == Metro && !m.paid);
      if (access != Boarding::Open) {
        notice = access == Boarding::Full ? "FULL / NEXT TRIP" : "TAP AT GATE";
        return;
      }
      if (l != Metro) {
        if (m.card < line.fareCents) {
          notice = "INSUFFICIENT TRANSIT CREDIT";
          return;
        }
        m.card -= line.fareCents;
      }
      ++m.transfers;
      a = {l, i, car,
           l == Metro ? V(offset - car * coach, -.86, 0)
                      : V(doorX, -.39, floorZ)};
      auto f = attachment(s);
      s.yaw -= atan2(f.axes[0].y, f.axes[0].x);
      s.feet = f.world(a.local);
      notice = "ON BOARD";
      return;
    }
  }
  notice = "WAIT AT MARKED DOOR";
}
} // namespace omg::industrial
