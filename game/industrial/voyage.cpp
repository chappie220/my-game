#include "game/industrial/commute.hpp"
#include <numbers>
namespace omg::industrial {
using namespace transport;
namespace {
double direction(V v) { return atan2(v.y, v.x); }
} // namespace
Frame Commute::travelFrame(const planet::IndustrialState &s) const {
  auto frame = s.voyage.frame(air, s.tick), base = cityFrame();
  return {base.world(frame.origin + V(corridor.end(), platformY, 0)),
          base.axes * frame.axes};
}
std::optional<double> Commute::harborFloor(Point point, const Voyage &v) const {
  auto q = point - Point(corridor.end(), platformY);
  auto local = q - employment::Waterfront::origin;
  if (employment::Waterfront::contains(local)) {
    if (employment::Waterfront::passable(local))
      return 0.;
    return {};
  }
  bool far = q.x > air.length * .5;
  auto p = Point(air.field(far).local(V(q, 0)));
  if (far || q.y >= AirRoute::fieldY - 143) {
    if (far && p.x >= 94 && p.x < 1200 && p.y >= -143 && p.y < -104)
      return 0.;
    if (far && p.x >= 1350 && p.x <= 2011. && std::abs(p.y + 854) < 7)
      return 0.;
    if (far && p.y < -143 && p.y >= -1190 && std::abs(p.x) < 1350) {
      for (auto lot : air.skyline)
        if (std::abs(p.x - lot.x) < 29 && std::abs(p.y - lot.y) < 32)
          return {};
      return 0.;
    }
    return (far ? air.alpine : air.harbor)
        .floor(p, v.pass == Pass::Boarding,
               !v.flight.running && far == v.flight.returning());
  }
  if (q.y > 1536 && q.y < 1710 && std::abs(q.x - 10) < 23)
    return 0.;
  if (q.x >= Seaway::shore)
    return Seaway::pier(q);
  if (q.x > 117 && q.x < 722 && std::abs(q.y - Seaway::spur(q.x)) < 2.3)
    return {};
  if (q.x > 670 && q.x < 741 && q.y < -80 && q.y > -340)
    return {};
  return harbor.ground(point);
}
// Flush before the next industrial exchange, player command and public
// frame boundary. Only autonomous motion can be batched while time advances.
void Commute::updateLogistics(std::uint64_t until, bool sync) {
  auto &s = state();
  auto &w = s.worksite;
  auto &task = s.line.jobs.task;
  auto offset = employment::Waterfront::origin +
                Point(corridor.end(), platformY) - urban();
  double d = length(offset);
  double dotView =
      glm::dot(cityFrame().axes * V(offset, 0), facing()) / std::max(1., d);
  auto tier = fidelity.select(d, dotView,
                              s.voyage.flight.running           ? 228.
                              : s.journey.aboard != Train::None ? 83.
                                                                : 2.82);
  visitedTiers |= 1u << unsigned(tier);
  bool blocked = s.controls.shutdown || s.controls.freightCut;
  logistics.update(
      until, tier,
      [&](auto) {
        s.voyage.ship.advance(air, 1, blocked);
        if (blocked)
          return;
        if (w.truck > 0 && !(task.active() &&
                             task.owner == employment::Occupation::TruckDriver))
          w.truck = std::max(0., w.truck - .12);
        if (w.fork > 0 &&
            !(task.active() &&
              task.owner == employment::Occupation::ForkliftOperator))
          w.fork = std::max(0., w.fork - .023);
      },
      sync);
}
void Commute::voyageStep() {
  auto &s = state();
  auto &v = s.voyage;
  updateLogistics(s.tick + 1, (s.tick + 1) % 120 == 0);
  if (!v.flight.running)
    return;
  auto &flight = v.flight;
  bool ready = true;
  if (flight.tick % 60 == 0) {
    auto pose = air.pose(flight.tick, flight.returning());
    ready = skyStream.prepare(air, pose, flight.returning(), 3);
  }
  flight.advance(air, ready);
}
bool Commute::voyageAction(Command cmd) {
  auto &s = state();
  auto &v = s.voyage;
  auto &flight = v.flight;
  auto &pilot = flight.pilot;
  auto &jobs = s.line.jobs;
  auto q = terminalPoint();
  using enum Carrier;
  using enum Command;
  auto leave = [&](V p) {
    s.yaw += direction(travelFrame(s).axes[0]);
    s.feet = cityFrame().world(V(corridor.end(), platformY, 0) + p);
    v.mode = Foot;
    v.vehicle = 0;
    v.local = {};
    outside = fast = false;
    notice = "ARRIVED";
  };
  auto enter = [&](Carrier mode, V local) {
    v.mode = mode;
    v.local = local;
    v.vehicle = v.identity(air);
    s.yaw -= direction(travelFrame(s).axes[0]);
    notice = "ON BOARD";
  };
  if (v.mode == Foot) {
    if (s.journey.aboard != Train::None || s.mobility.ride.aboard() ||
        urban().x <= network.span)
      return false;
    bool far = q.x > air.length * .5;
    if (cmd != Use)
      return false;
    auto forecourt = air.field(far).local(V(q, 0));
    if ((!far && q.y >= 82 && q.y < 1728 && std::abs(q.x) < 35) ||
        (far && forecourt.y <= -108 && forecourt.y >= -141)) {
      auto p = (far ? air.alpineBus(s.tick) : air.bus(s.tick)).local(V(q, 0));
      if (air.busOpen(s.tick) && distance(Point(p), Point(doorX, -2.07)) < 1.04)
        enter(far ? AlpineBus : Bus, {doorX, -.35, floorZ});
      else
        notice = "WAIT AT AIRPORT BUS";
      return true;
    }
    if (far || q.y >= AirRoute::fieldY - 143) {
      auto p = forecourt;
      if (std::abs(p.x) < 2 && std::abs(p.y + 61) < 2.72) {
        v.pass = Pass::Checked;
        notice = "CHECKED IN";
      } else if (std::abs(p.x - 12) < 1.5 && std::abs(p.y + 48) < 2 &&
                 v.pass == Pass::Checked) {
        if (flight.returning() != far)
          notice = "NO FLIGHT HERE";
        else {
          v.pass = Pass::Boarding;
          notice = "GATE A1 OPEN";
        }
      } else if (p.y > -3.1 && v.pass == Pass::Boarding) {
        enter(Aircraft, {12, -1.74, 0});
        v.pass = Pass::None;
      } else if (far)
        notice = "ALPINE CITY / A1";
      else
        notice = "CHECK IN THEN GATE A1";
      return true;
    }
    if (q.x > 730) {
      if (q.y < -42) {
        notice = v.ship.load(s.journey.freight) ? "C1 / STEEL LOADED"
                                                : "NO EXPORT SLOT";
      } else {
        double side = q.x > 1300 ? 1. : -1.;
        auto point = Seaway::ferry(s.tick).world({side * 18., 0, 0});
        if (Seaway::open(s.tick) && distance(q, Point(point)) < 1.6)
          enter(Ferry, {side * 17.6, 0, 0});
        else
          notice = "W1 / WAIT AT GANGWAY";
      }
      return true;
    }
    return false;
  }
  if (cmd == Offset) {
    outside = !outside;
    return true;
  }
  if (cmd == Power) {
    fast = !fast;
    notice = fast ? "FAST TRANSIT" : "NORMAL TIME";
    return true;
  }
  if (v.onBus()) {
    if (cmd == Use && air.busOpen(s.tick) && std::abs(v.local.x - doorX) < .46)
      leave(v.frame(air, s.tick).world({doorX, -2.07, 0}));
    return true;
  }
  if (v.mode == Ferry) {
    double side = (s.tick / Seaway::leg) % 2 ? 1. : -1.;
    if (cmd == Use && Seaway::open(s.tick) && v.local.x * side > 16.8)
      leave({side < 0 ? Seaway::shore + 20 : Seaway::island - 20, Seaway::berth,
             0});
    return true;
  }
  auto pose = air.pose(flight.tick, flight.returning());
  auto atGate = !flight.running;
  auto release = [&] {
    v.cockpit = false;
    v.local = {12.8, 0, 0};
    outside = fast = false;
  };
  if (v.cockpit) {
    if (cmd == Abandon) {
      jobs.advance(employment::Stage::Abandoned);
      jobs.task.pauses = 0;
      pilot = {};
      release();
      notice = "FLIGHT RELEASED";
    } else if (cmd == Pause) {
      if (atGate && flight.tick == air.duration &&
          (pilot.relief || jobs.task.stage == employment::Stage::Rework)) {
        ++flight.leg;
        flight.tick = 0;
        pilot.claim(jobs, air, flight.leg);
        notice = "NEW LEG / E RELEASE";
      } else if (flight.running && !pilot.relief) {
        fast = false;
        jobs.task.pauses ^= employment::bit(employment::PauseReason::Manual);
        notice = jobs.task.pauses ? "FLIGHT HELD / J RESUME" : "FLIGHT RESUMED";
      }
    } else if (cmd == Part && flight.running && !pilot.relief) {
      pilot.handOver(jobs);
      notice = "NPC RELIEF / NO PAY";
    } else if (!pilot.relief) {
      if (cmd == Use && atGate && flight.tick == 0)
        flight.running = true;
      else if (cmd == Fixture && flight.running)
        pilot.confirm(pose);
      else if (cmd == Use && flight.tick == air.duration &&
               jobs.task.stage == employment::Stage::Running) {
        if (pilot.settle(jobs, flight.leg)) {
          release();
          notice = "FLIGHT ACCEPTED";
        } else
          notice = "REJECTED / J RE-FLY";
      }
    }
    return true;
  }
  if (cmd == Career && !flight.tick && !v.seated && v.local.x > 12.62 &&
      !jobs.task.active()) {
    pilot.claim(jobs, air, flight.leg);
    v.cockpit = true;
    v.local = {14.14, .421, 0};
    s.yaw = 0;
    s.pitch = -.196;
    notice = "E RELEASE FLIGHT";
  } else if (cmd == Seat) {
    if (v.seated) {
      v.local.y = 0;
      v.seated = false;
    } else if (std::abs(v.local.x) < 9.92) {
      v.local.x = .84 * (floor(v.local.x / .84) + .5);
      v.local.y = sin(s.yaw) < 0 ? -1.43 : 1.43;
      v.seated = true;
    }
  } else if (cmd == Use && atGate) {
    if (flight.tick == air.duration && !v.seated &&
        std::abs(v.local.x - 12) < .56 && v.local.y < -1.32) {
      ++flight.leg;
      flight.tick = 0;
      leave(air.field(flight.returning()).world({12, -2.37, AirRoute::floorZ}));
      v.pass = Pass::Boarding;
    } else if (!flight.tick && v.seated) {
      flight.running = true;
      notice = "DEPARTING";
    } else
      notice = "SEAT OR FORWARD DOOR";
  }
  return true;
}
void Commute::step(Input input) {
  if ((input.action == Command::Water || input.action == Command::Sewer) &&
      inWaterfront()) {
    auto target = input.action == Command::Water ? 20. : 7.25;
    auto hours = target - civicHour();
    if (hours <= 0)
      hours += 24.;
    auto end = state().tick + std::uint64_t(std::ceil(hours * 216000.));
    while (state().tick < end)
      tick({});
    updateLogistics(end, true);
    notice = "REST COMPLETE";
    return;
  }
  tick(input);
  updateLogistics(state().tick, true);
  if (!fast || input.action == Command::Save || input.action == Command::Load)
    return;
  auto &v = state().voyage;
  unsigned steps = 1;
  if (v.mode == Carrier::Aircraft && v.flight.running) {
    auto phase = air.pose(v.flight.tick, v.flight.returning()).phase;
    using enum FlightPhase;
    steps = phase == Cruise                       ? 1200
            : phase == Climb || phase == Descent  ? 120
            : phase == TaxiOut || phase == TaxiIn ? 24
                                                  : 1;
  } else if (v.mode == Carrier::Ferry || v.onBus())
    steps = 24;
  for (unsigned i = 1; i < steps; i++)
    tick({});
  updateLogistics(state().tick, true);
}
} // namespace omg::industrial
