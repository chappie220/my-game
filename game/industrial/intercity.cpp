#include "game/industrial/commute.hpp"
#include <numbers>
namespace omg::industrial {
using namespace transport;
using enum Train;
namespace {
double angle(V v) { return atan2(v.y, v.x); }
} // namespace
Point Commute::terminalPoint() const {
  Point p = urban();
  return p -
         Point(p.x > network.span ? corridor.end() : corridor.start, platformY);
}
Frame Commute::trainFrame(const planet::IndustrialState &s) const {
  auto f = s.journey.frame(corridor, s.tick), root = cityFrame();
  return {root.world(f.origin), root.axes * f.axes};
}
V Commute::trainFeet(const planet::IndustrialState &s) const {
  auto &j = s.journey;
  auto p = j.local;
  if (j.train())
    p.x -= Journey::coachAt(p.x);
  return trainFrame(s).world(p);
}
bool Commute::railReady(Train train, unsigned budget) {
  auto &s = state();
  if (train == None || train == Shuttle) {
    auto p = urban().x;
    double u = p - corridor.start;
    bool back = u > runLength * .5;
    return stream.prepare(
        corridor,
        train == Shuttle || s.mobility.ride.aboard() ? world::Travel::Bus
                                                     : world::Travel::Foot,
        u, train == Shuttle ? 11. : 0., back ? -1 : 1, budget);
  }
  auto m = s.journey.motion(corridor, train, s.tick);
  return stream.prepare(corridor,
                        train == G101 ? world::Travel::Express
                                      : world::Travel::Conventional,
                        m.station, m.velocity, m.returning ? -1 : 1, budget) &&
         stream.supported(corridor, train, m);
}
void Commute::railStep() {
  auto &s = state();
  auto &j = s.journey;
  bool ready = true;
  if (j.aboard != None ||
      (!s.voyage.aboard() && downtown() && !s.mobility.ride.aboard() &&
       std::abs(terminalPoint().x) < 350 && depth() > -.2))
    ready = railReady(j.aboard, 2);
  if (j.aboard == K201 && !ready)
    ++j.localDelay;
  j.duty.step(s.line.jobs, corridor.express, s.controls.shutdown,
              j.aboard != G101 || ready);
  j.freight.advance(s.chain, corridor.goods,
                    s.controls.shutdown || s.controls.freightCut);
}
bool Commute::railAction(Command cmd) {
  auto &s = state();
  auto &j = s.journey;
  auto &r = j.duty;
  auto &jobs = s.line.jobs;
  auto &pass = s.mobility.card;
  auto q = terminalPoint();
  auto tap = [&](unsigned cost) {
    if (pass < cost) {
      notice = "R RENEW TRANSIT CARD";
      return false;
    }
    pass -= cost;
    return true;
  };
  if (j.aboard == None) {
    if (s.mobility.ride.aboard() || std::abs(q.x) > 460 || depth() < -.1)
      return false;
    if (cmd == Command::Part && std::abs(q.y) < 75) {
      pass = 10000;
      notice = "CARD RENEWED";
      return true;
    }
    if (cmd != Command::Use)
      return false;
    bool atHarbor = urban().x > network.span;
    if (std::abs(q.y - 17.) < 2.7 && std::abs(q.x - 1.66) < 1.6) {
      if (q.y < 17) {
        notice = "FREE EXIT";
        return true;
      }
      if (!j.ticket && tap(network.line(Service::HighSpeed).fareCents))
        j.ticket = true;
      if (j.ticket)
        notice = "G101 / GATE OPEN";
      return true;
    }
    if (atHarbor && q.y > 30) {
      auto f = corridor.shuttle(s.tick);
      auto p = f.local(V(urban(), 0));
      if (s.tick % 4860 < 60 || s.tick % 4860 > 900 ||
          distance(Point(p), Point(doorX, -2.08)) > .91)
        notice = "WAIT AT H6 FRONT DOOR";
      else if (tap(200)) {
        j.aboard = Shuttle;
        j.local = {doorX, -.35, floorZ};
      }
    } else if ((q.y > -4 && q.y < 3.6) || (q.y > -28 && q.y < -26.4)) {
      auto kind = q.y < 0 ? K201 : G101;
      auto m = j.motion(corridor, kind, s.tick);
      double x = urban().x - corridor.start - m.station;
      if (!m.open() || !Journey::door(x))
        notice = "WAIT AT OPEN DOOR";
      else if (kind == G101 && !j.ticket)
        notice = "TAP AT G101 GATE";
      else if (kind == G101 || tap(1000)) {
        j.ticket = false;
        j.aboard = kind;
        j.local = {x, 1.154, 0};
      }
    } else
      return false;
    if (j.aboard != None) {
      j.trainId = corridor.vehicle(j.aboard);
      s.yaw -= angle(trainFrame(s).axes[0]);
      notice = "ON BOARD";
      railReady(j.aboard, 32);
    }
    return true;
  }
  auto leave = [&](Point p) {
    s.yaw += angle(trainFrame(s).axes[0]);
    s.feet = cityFrame().world({p, 0});
    j.aboard = None;
    j.local = {};
    j.trainId = 0;
    outside = false;
    notice = "ALIGHTED";
  };
  if (j.aboard == Shuttle) {
    if (cmd == Command::Use && s.tick % 4860 >= 60 && s.tick % 4860 <= 900 &&
        std::abs(j.local.x - doorX) < .25)
      leave(Point(corridor.shuttle(s.tick).world({doorX, -2.08, 0})));
    else
      notice = "WAIT FOR H6 STOP";
    return true;
  }
  auto m = j.motion(corridor, j.aboard, s.tick);
  if (j.cab) {
    auto finish = [&] {
      j.cab = false;
      j.local.x = std::copysign(37., j.local.x);
      outside = false;
    };
    if (cmd == Command::Abandon) {
      jobs.advance(employment::Stage::Abandoned);
      jobs.task.pauses = 0;
      r.authorized = r.manualStop = false;
      finish();
      notice = "RUN RELEASED";
    } else if (cmd == Command::Pause) {
      if (jobs.task.pauses || jobs.task.stage == employment::Stage::Rework) {
        if (!m.open()) {
          notice = "WAIT FOR NEXT TERMINAL";
          return true;
        }
        r.resume(jobs, m);
        j.local.x = m.returning ? -39 : 39;
        s.yaw = m.returning ? std::numbers::pi : 0;
        notice = "E / NEW DEPARTURE";
      } else {
        r.relieve(jobs);
        notice = "NPC RELIEF / NO CREDIT";
      }
    } else if (!jobs.task.pauses &&
               jobs.task.stage == employment::Stage::Running) {
      if (cmd == Command::Use) {
        if (!r.authorized) {
          r.dispatch(m, corridor.cabSignal(m, s.controls.shutdown) ==
                            Aspect::Stop);
          notice = r.authorized ? "TRACTION ENABLED" : "RED SIGNAL";
        } else if (m.returning != r.returning || r.manualStop) {
          if (r.handoff(jobs, m)) {
            finish();
            notice = "ACCEPTED / G101";
          } else
            notice = "REJECTED / J RERUN";
        } else {
          r.brake(m);
          notice = r.automaticStop ? "STOP ARMED" : "LIMIT ACKNOWLEDGED";
        }
      } else if (cmd == Command::Fixture)
        r.brake(m);
      else if (cmd == Command::Part)
        r.limited = false;
    }
    return true;
  }
  if (cmd == Command::Career) {
    if (j.aboard != G101 || !m.open() || j.seated || jobs.task.active() ||
        j.local.x * (m.returning ? -1 : 1) < 36.25) {
      notice = "SIGN ON AT LEADING CAB";
      return true;
    }
    r.claim(jobs, m);
    j.cab = true;
    j.local = {m.returning ? -39. : 39., 0, 0};
    s.yaw = m.returning ? std::numbers::pi : 0;
    s.pitch = -.21;
    outside = false;
    notice = "E AUTHORIZE / F RESTRICT";
  } else if (cmd == Command::Offset)
    outside = !outside;
  else if (cmd == Command::Seat) {
    if (j.seated) {
      j.seated = false;
      j.local.y = 0;
    } else if (std::abs(j.local.x - Journey::coachAt(j.local.x)) < 6.2 &&
               std::abs(j.local.x) < 35.) {
      auto center = Journey::coachAt(j.local.x);
      j.local.x = center + 1.132 * std::round((j.local.x - center) / 1.132);
      j.seated = true;
      j.local.y = sin(s.yaw) > 0 ? 1.14 : -1.14;
    } else
      notice = "MOVE TO SEAT ROW";
  } else if (cmd == Command::Use) {
    if (!j.seated && m.open() && Journey::door(j.local.x) && j.local.y > .61)
      leave({corridor.start + m.station + j.local.x,
             platformY + (j.aboard == K201 ? -27.42 : 2.48)});
    else
      notice = "WAIT AT PLATFORM DOOR";
  }
  return true;
}
} // namespace omg::industrial
