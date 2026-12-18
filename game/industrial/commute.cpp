#include "game/industrial/commute.hpp"
#include "engine/planet/coordinates.hpp"
#include <iostream>
#include <numbers>
namespace omg::industrial {
using namespace transport;
using employment::Stage;
using industry::Action;
namespace {
double heading(Point v) { return std::atan2(v.y, v.x); }
double angle(double a) { return std::remainder(a, 2 * std::numbers::pi); }
} // namespace
Commute::Commute(std::filesystem::path path)
    : slot_(std::move(path)), survey(architecture::manufacturing()),
      site(architecture::select(survey)),
      campus(architecture::generateCampus(survey, site, survey.site.layout.id)
                 .or_else(
                     [](architecture::Unbuilt cause) -> architecture::Proposal {
                       throw std::runtime_error(
                           "industrial campus unbuilt, reason " +
                           std::to_string(int(cause)));
                     })
                 .value()),
      field(campus, survey, def_),
      distribution(energy::Distribution::connect(survey.utilities, site.plant)),
      network(campus, field, site.bus, survey.site.layout.id),
      corridor(network.seed, network.metro.x[2] + 16, field.occupancy),
      harbor(network.seed, corridor.end()),
      air(def_,
          planet::Tangent::at(
              survey.site.candidates.at(*survey.site.chosen).up * def_.radius)
              .planet(cityFrame().world(
                  {corridor.end(),
                   platformY + AirRoute::fieldY + AirRoute::runwayY, 0})),
          harbor.id, harbor.lots.size() * 416) {
  auto &s = world_.industrial.emplace();
  s.layout = survey.site.layout.id;
  s.home = site.rooms[0].building;
  s.route = site.bus.id;
  s.vehicle = site.bus.vehicle;
  s.line = industry::Line::open(site.plant);
  auto &room = site.rooms[0];
  s.feet = room.world(architecture::homePoint);
  s.yaw = heading(Point(-room.frame.axes[1]));
  s.pitch = -.13;
  world_.expedition.up = survey.site.candidates.at(*survey.site.chosen).up;
  world_.hour = 12;
  if (!slot_.empty() && (std::filesystem::exists(slot_) ||
                         std::filesystem::exists(slot_.string() + ".prev")))
    reload();
  std::clog << "[Industrial] layout=" << state().layout
            << " residence=" << state().home << " plant=" << site.plant.id
            << " factory=" << site.plant.building << " route=" << site.bus.id
            << " meters=" << site.bus.legs[0].back().station << "/"
            << site.bus.legs[1].back().station
            << " revision=" << world_.expedition.revision << '\n';
}
void Commute::reload() {
  auto candidate = planet::loadWorld(slot_, def_);
  if (!candidate || !candidate->industrial)
    throw std::invalid_argument("industrial-city save required");
  auto &s = *candidate->industrial;
  auto &p = site.plant;
  if (s.layout != survey.site.layout.id || s.home != site.rooms[0].building ||
      s.route != site.bus.id || s.vehicle != site.bus.vehicle ||
      s.line.plant != p.id ||
      s.bus.distance >= site.bus.legs[s.bus.leg].back().station ||
      s.line.service.power > p.power.served ||
      s.line.service.water > p.water.served ||
      s.line.service.sewage > p.drain.served)
    throw std::invalid_argument("industrial survey or allocation mismatch");
  for (auto [id, count] : s.mined)
    if (id != field.mine.seam.id || count > field.mine.seam.tonnes)
      throw std::invalid_argument("invalid ore delta");
  auto &work = s.line.jobs.task;
  auto drawn = field.mine.seam.tonnes - field.mine.seam.remaining(s.mined);
  bool cartPending = work.owner == employment::Occupation::Miner &&
                     work.active() && work.stage != Stage::Claimed;
  if (drawn < s.line.jobs.careers[3].qualified + cartPending)
    throw std::invalid_argument("missing mine depletion");
  if (!s.rider) {
    auto pos = Point(s.feet);
    auto q = campus.source.local(pos);
    bool yard = campus.contains(q);
    if (s.lift.moving() && !field.lab.cabin(q - Point(field.lab.lobby)))
      throw std::invalid_argument("lift attachment mismatch");
    auto &home = site.rooms[0];
    auto local = home.local(pos);
    auto &ride = s.mobility.ride;
    auto &v = s.voyage;
    if (employment::Waterfront::driving(work)) {
      auto mount = Point(cityFrame().local(s.feet)) -
                   Point(corridor.end(), platformY) -
                   employment::Waterfront::origin;
      if (distance(mount, s.worksite.vehicle(work.owner)) > 1.39 ||
          v.aboard() || ride.aboard() || s.journey.aboard != Train::None)
        throw std::invalid_argument("invalid freight vehicle attachment");
    }
    if (v.flight.tick > air.duration ||
        (v.flight.running && v.flight.tick == air.duration) ||
        (!v.flight.running && v.flight.tick && v.flight.tick != air.duration) ||
        v.ship.elapsed >= 2 * Shipping::span(air) ||
        (v.ship.elapsed &&
         bool(v.ship.tons) != (v.ship.elapsed < Shipping::span(air))))
      throw std::invalid_argument("invalid flight or shipping clock");
    if (v.aboard()) {
      if (v.vehicle != v.identity(air) ||
          distance(s.feet, travelFrame(s).world(v.local)) > 1.e-6)
        throw std::invalid_argument("invalid flight or vessel attachment");
      if (v.mode == Carrier::Aircraft)
        skyStream.prepare(air, air.pose(v.flight.tick, v.flight.returning()),
                          v.flight.returning(), 12);
    } else if (s.journey.aboard != Train::None) {
      if (s.journey.trainId != corridor.vehicle(s.journey.aboard) ||
          distance(trainFeet(s), s.feet) > 1e-6)
        throw std::invalid_argument("invalid intercity attachment");
    } else if (ride.aboard()) {
      if (distance(attachment(s).world(ride.local), s.feet) > 1e-6)
        throw std::invalid_argument("transit attachment mismatch");
    } else if (q.x < network.gateway.x) {
      double depth = s.feet.z - campus.source.frame.origin.z;
      auto districtPoint = network.gateway - q;
      auto floor = districtPoint.x >= network.span
                       ? harborFloor(districtPoint, v)
                       : network.ground(districtPoint, s.mobility.paid, depth);
      if (!floor || std::abs(*floor - depth) > 1e-6)
        throw std::invalid_argument("invalid district position");
    } else if (auto z = field.ground(q, s.lift); z) {
      if (std::abs(*z + campus.source.frame.origin.z - s.feet.z) > 1.e-6)
        throw std::invalid_argument("invalid underground height");
    } else if (yard ? (!campus.clear(q, s.open[1]) ||
                       glm::distance(campus.world(q), s.feet) > 1.e-6)
                    : (!home.clear(local, s.open[0]) ||
                       glm::distance(home.world(local), s.feet) > 1.e-6))
      throw std::invalid_argument("invalid saved pedestrian position");
  }
  auto restored = s.line;
  if (s.line.service.regional !=
      distribution.run(site.plant, s.controls, s.chain.load()).reasons)
    throw std::invalid_argument("inconsistent energy allocation");
  restored.refresh(p);
  if (restored.jobs.task.pauses != s.line.jobs.task.pauses)
    throw std::invalid_argument("inconsistent workshop pauses");
  if (s.rider && glm::distance(s.feet, site.bus.pose(s.bus.leg, s.bus.distance)
                                           .world(s.rider->local)) > 1.e-6)
    throw std::invalid_argument("passenger attachment mismatch");
  fast = outside = tradeMap = craneView = false;
  world_ = std::move(*candidate);
  logistics.through = state().tick;
  if (state().journey.aboard != Train::None &&
      !railReady(state().journey.aboard, 32))
    throw std::logic_error("rail stream failed to prime the saved envelope");
  notice = "SLOT RESTORED";
}
void Commute::save() {
  if (slot_.empty()) {
    notice = "NO WORLD SLOT";
    return;
  }
  auto up = survey.site.candidates.at(*survey.site.chosen).up;
  auto tangent = planet::Tangent::at(up * def_.radius);
  world_.expedition.up = planet::unitDirection(tangent.planet(state().feet));
  if (urban().x > network.span) {
    auto relative =
        cityFrame().local(state().feet) - V(corridor.end(), platformY, 0);
    world_.expedition.up = normalize(air.globe(relative));
    world_.expedition.altitude = 1.75 + std::max(0., relative.z);
  } else
    world_.expedition.altitude = 1.75;
  world_.hour = air.hour(state().tick);
  world_.expedition.heading = std::numbers::pi / 2 - heading(Point(facing()));
  world_.pitch = state().pitch;
  planet::saveWorld(slot_, def_, world_);
  notice = "SAVED";
}
Frame Commute::vehicle() const {
  return site.bus.pose(state().bus.leg, state().bus.distance);
}
V Commute::eye() const {
  auto &s = state();
  if (s.voyage.aboard())
    return s.feet + travelFrame(s).axes[2] * (s.voyage.seated    ? 1.18
                                              : s.voyage.cockpit ? 1.52
                                                                 : 1.63);
  if (s.journey.cab)
    return s.feet + trainFrame(s).axes *
                        V{s.journey.duty.returning ? .255 : -.255, 0, 1.688};
  if (s.journey.aboard != Train::None)
    return s.feet + trainFrame(s).axes[2] * (s.journey.seated ? 1.18 : 1.62);
  return s.rider ? vehicle().world(
                       s.rider->local +
                       V(0, 0,
                         std::lerp(1.66, 1.23,
                                   double(s.rider->sitting) / sitDuration)))
                 : s.feet + V(0, 0, 1.66);
}
V Commute::facing() const {
  auto &s = state();
  V v{std::cos(s.pitch) * std::cos(s.yaw), std::cos(s.pitch) * std::sin(s.yaw),
      std::sin(s.pitch)};
  if (s.voyage.aboard())
    return travelFrame(s).axes * v;
  if (s.journey.aboard != Train::None)
    return trainFrame(s).axes * v;
  if (s.mobility.ride.aboard())
    return attachment(s).axes * v;
  return s.rider ? vehicle().axes * v : v;
}
unsigned Commute::nearest() const {
  auto p = Point(state().feet);
  if (inField())
    return 1;
  if (!state().rider && campus.contains(campus.source.local(p)))
    return 1;
  return glm::distance(p, site.bus.stops[1].platform) <
                 glm::distance(p, site.bus.stops[0].platform)
             ? 1
             : 0;
}
bool Commute::atPanel() const {
  return !state().rider &&
         glm::distance(site.rooms[1].local(Point(state().feet)),
                       architecture::operatorPoint) < 1.15;
}
bool Commute::atAssembly() const {
  auto q = campus.hall(architecture::Program::Assembly)
               .local(campus.source.local(Point(state().feet)));
  return !state().rider &&
         glm::distance(q, architecture::assemblyTerminal) < 1.81;
}
void Commute::board() {
  auto &s = state();
  auto f = vehicle();
  unsigned k = nearest();
  auto &platform = site.bus.stops[k].platform;
  auto q = f.local(s.feet);
  auto gap = s.rider ? glm::distance(Point(q), Point(doorX, -.35))
                     : glm::distance(Point(s.feet), platform);
  auto &room = site.rooms[k];
  bool blocked =
      s.rider ? (s.rider->sitting || std::abs(q.x - doorX) > doorClearance ||
                 !room.clear(room.local(platform), s.open[k]))
              : std::abs(q.x - doorX) > doorClearance;
  if (s.bus.access(k, gap, blocked) != Access::Ready) {
    notice = "WAIT AT OPEN DOOR";
    return;
  }
  if (!s.rider) {
    auto &line = network.line(Service::B1);
    auto t = service(line, s.tick);
    if (t.load >= line.capacity) {
      notice = "FULL / NEXT TRIP";
      return;
    }
    if (s.mobility.card < line.fareCents) {
      notice = "R RENEW TRANSIT PASS";
      return;
    }
    s.mobility.card -= line.fareCents;
  }
  s.stepFrom = q;
  if (s.rider)
    s.crossing = -36;
  else {
    s.rider = Passenger{q};
    s.crossing = 36;
    s.yaw = angle(s.yaw - heading(Point(f.axes[0])));
  }
  notice.clear();
}
void Commute::operate(Command cmd) {
  auto &s = state();
  if (cmd == Command::Receipts) {
    showReceipts = !showReceipts;
    return;
  }
  if (downtown()) {
    if (inWaterfront()) {
      civicCommand(cmd);
      return;
    }
    if (!voyageAction(cmd) && !railAction(cmd))
      transitAction(cmd);
    return;
  }
  if (atPower()) {
    dispatch(cmd);
    return;
  }
  if (inField()) {
    fieldAction(cmd);
    return;
  }
  if (cmd == Command::Part && !s.rider &&
      distance(Point(s.feet), site.bus.stops[nearest()].platform) < 1.4) {
    s.mobility.card = 10000;
    notice = "MUNICIPAL PASS RENEWED";
    return;
  }
  if (cmd == Command::Career) {
    using employment::Occupation;
    auto &jobs = s.line.jobs;
    auto next = atAssembly() ? Occupation::AutomotiveAssembler
                : jobs.occupation == Occupation::IndustrialRobotOperator
                    ? Occupation::BusDriver
                : jobs.occupation == Occupation::BusDriver && !atPanel()
                    ? Occupation::AutomotiveAssembler
                    : Occupation::IndustrialRobotOperator;
    if (!jobs.switchTo(next))
      notice = "FINISH OR ABANDON FIRST";
    else
      notice = std::string(employment::catalog[unsigned(next)]);
    return;
  }
  if (cmd == Command::Seat && s.rider) {
    auto &passenger = *s.rider;
    if (passenger.local.x > 1.05) {
      notice = "WALK INTO AISLE";
      return;
    }
    if (!passenger.sitting)
      passenger.aisle = passenger.local;
    passenger.seated = !passenger.seated;
    notice = passenger.seated ? "SEATED" : "STANDING";
    return;
  }
  if (cmd == Command::Use) {
    if (s.rider) {
      board();
      return;
    }
    auto k = nearest();
    auto &r = site.rooms[k];
    Point q = r.local(Point(s.feet));
    if (glm::length(q) < 1.48 && std::abs(q.y) > .35) {
      s.open[k] = !s.open[k];
      notice = s.open[k] ? "DOOR OPEN" : "DOOR CLOSED";
      return;
    }
    if (glm::distance(Point(s.feet), site.bus.stops[k].platform) < 1.4) {
      board();
      return;
    }
  }
  bool assembly = atAssembly();
  if (!atPanel() && !assembly) {
    notice = "MOVE CLOSER";
    return;
  }
  auto &l = s.line;
  if (l.jobs.occupation !=
      (assembly ? employment::Occupation::AutomotiveAssembler
                : employment::Occupation::IndustrialRobotOperator)) {
    notice = assembly ? "TAB / SELECT ASSEMBLER" : "TAB / SELECT OPERATOR";
    return;
  }
  auto &u = l.service;
  auto &p = site.plant;
  auto doWork = [&](Action a) {
    auto commodity = assembly ? economy::Good::Cars : economy::Good::Machinery;
    auto result = l.act(a, p, 10000,
                        economy::offerBP(s.chain.market, commodity,
                                         s.chain.bin(commodity).available));
    constexpr std::array messages{"OK",
                                  "CHECK TASK STEP",
                                  "FIXTURE MISMATCH",
                                  "INTERLOCK ACTIVE",
                                  "REJECTED / OFFSET",
                                  "PAID / RECEIPT",
                                  "ALREADY PAID"};
    if (result == industry::Result::Paid && !slot_.empty())
      save();
    notice = messages.at(unsigned(result));
  };
  switch (cmd) {
  case Command::Power:
    u.power = u.power ? 0 : p.power.served;
    break;
  case Command::Water:
    u.water = u.water ? 0 : p.water.served;
    break;
  case Command::Sewer:
    u.sewage = u.sewage ? 0 : p.drain.served;
    break;
  case Command::Freight:
    u.freight = !u.freight;
    break;
  case Command::Fault:
    u.fault = !u.fault;
    break;
  case Command::Deliver: {
    constexpr std::array messages{"STEEL RECEIVED", "STEEL OUT OF STOCK",
                                  "DELIVERY BLOCKED"};
    notice = messages.at(unsigned(s.chain.deliverSteel(l, p)));
    break;
  }
  case Command::Ship:
    doWork(Action::Ship);
    break;
  case Command::Part:
    doWork(Action::SelectPart);
    break;
  case Command::Fixture:
    doWork(Action::SelectFixture);
    break;
  case Command::Offset:
    doWork(Action::Offset);
    break;
  case Command::Pause:
    doWork(Action::Pause);
    break;
  case Command::Abandon:
    doWork(Action::Abandon);
    break;
  case Command::Use:
    switch (l.jobs.task.stage) {
    case Stage::Claimed:
      doWork(Action::Reserve);
      break;
    case Stage::Reserved:
    case Stage::Rework:
      doWork(Action::Clamp);
      break;
    case Stage::Clamped:
      doWork(Action::Run);
      break;
    case Stage::AwaitingInspection:
      doWork(Action::Submit);
      break;
    case Stage::Running:
      if (assembly)
        doWork(Action::Tighten);
      else
        notice = "CYCLE ACTIVE";
      break;
    case Stage::Settled:
    case Stage::Offered:
    case Stage::Abandoned:
      doWork(Action::Claim);
      break;
    case Stage::Accepted:
      throw std::logic_error("uncommitted acceptance");
    }
    break;
  default:
    throw std::logic_error("non-workshop command");
  }
}
void Commute::walk(Point delta) {
  auto &s = state();
  auto &j = s.journey;
  auto &v = s.voyage;
  if (v.aboard()) {
    if (!v.seated && !v.cockpit && v.clear(Point(v.local) + delta))
      v.local += V(delta, 0.);
    return;
  }
  if (j.aboard != Train::None) {
    if (!j.seated && !j.cab && j.clear(Point(j.local) + delta))
      j.local += V(delta, 0.);
    return;
  }
  if (s.mobility.ride.aboard()) {
    auto next = s.mobility.ride;
    next.local += V(delta, 0);
    if (next.line == Service::Metro && next.car * next.local.x < -coach) {
      next.local.x += 2 * next.car * coach;
      next.car = -next.car;
    }
    if (transport::interior(next))
      s.mobility.ride = next;
    return;
  }
  if (downtown() || (!s.rider && inField() && position().x < -278)) {
    Point dest = network.gateway - campus.source.local(Point(s.feet) + delta);
    if (dest.x > 0) {
      bool coastal = dest.x >= network.span;
      auto z = coastal ? harborFloor(dest, v)
                       : network.ground(dest, s.mobility.paid, depth());
      auto p =
          dest - Point(coastal ? corridor.end() : corridor.start, platformY);
      if (std::abs(p.y - 17.) < .42 &&
          std::abs(p.x - 1.66) < (coastal ? 70 : 5.6) &&
          ((!j.ticket && p.y <= terminalPoint().y) ||
           std::abs(p.x - 1.66) > .62))
        return;
      if (p.y > 19.9)
        j.ticket = false;
      if (coastal) {
        if (air.field(p.x > air.length / 2).local(V(p, 0)).y < -91)
          v.pass = Pass::None;
        auto apron =
            (p.x > air.length * .5 ? air.alpineBus(s.tick) : air.bus(s.tick))
                .local(V(p, 0));
        if (std::abs(apron.x) < 4.42 && std::abs(apron.y) < 1.442)
          return;
        auto shuttle = corridor.shuttle(s.tick).local(V(dest, 0));
        if (std::abs(shuttle.x) < 4.41 && std::abs(shuttle.y) < 1.44)
          return;
      }
      if (!z || std::abs(*z - depth()) > .36)
        return;
      if (*z > -.1)
        for (auto l : {Service::B2, Service::B3})
          for (unsigned i = 0; i < 2; i++) {
            auto local = network.vehicle(l, trip(l, i)).local(V(dest, 0));
            if (std::abs(local.x) < halfLength + .23 &&
                std::abs(local.y) < halfWidth + .23)
              return;
          }
      s.feet = cityFrame().world(V(dest, *z));
      if (dest.y < 15)
        s.mobility.paid = false;
      return;
    }
    if (std::abs(dest.y) > 1.35)
      return;
  }
  if (s.rider) {
    auto &passenger = *s.rider;
    auto next = passenger.local + V(delta, 0);
    if (!passenger.sitting && cabinClear(Point(next)))
      passenger.local = next;
    return;
  }
  auto k = nearest();
  auto &r = site.rooms[k];
  auto pos = Point(s.feet) + delta;
  auto q = r.local(pos);
  if (k && q.x < -27) {
    auto h = field.ground(q, s.lift);
    if (!h)
      return;
    if (std::abs(campus.source.frame.origin.z + *h - s.feet.z) > .36)
      return;
    auto relative = q - Point(field.lab.lobby);
    if (relative.x < -6.1 && relative.x > -12. && relative.y >= 4 &&
        relative.y < 15 && s.lift.level <= 0) {
      int level = (relative.x < -9.5 ? 0 : -1) - (relative.y >= 9.5);
      s.lift = {level, level, field.lab.z(level)};
    }
    auto &task = s.line.jobs.task;
    if (task.owner == employment::Occupation::Miner &&
        task.stage == Stage::Running &&
        (std::abs(q.x - field.mine.drift.portal.x) > 1.15 ||
         q.y > field.mine.drift.portal.y + 28.5 ||
         q.y < field.mine.drift.portal.y - 7.31))
      return;
    s.feet = r.frame.world({q, *h});
    return;
  }
  if (!(k ? campus.clear(q, s.open[1]) : r.clear(q, s.open[0])))
    return;
  if (k == 1) {
    auto pose = industry::forward(s.line.robot.angles);
    for (double z : {.3, .8, 1.3, 1.7})
      if (pose.intersects(V(q, z) - architecture::base, .25))
        return;
  }
  auto feet = k ? campus.world(q) : r.world(q);
  auto local = vehicle().local(feet);
  if (std::abs(local.x) < halfLength + .25 &&
      std::abs(local.y) < halfWidth + .25)
    return;
  s.feet = feet;
}
void Commute::tick(Input input) {
  if (!std::isfinite(input.forward) || !std::isfinite(input.side) ||
      !std::isfinite(input.turn) || !std::isfinite(input.tilt))
    throw std::logic_error("invalid industrial controls");
  auto &s = state();
  if (input.action == Command::Load) {
    if (slot_.empty() || !world_.expedition.revision) {
      notice = "NO CHECKPOINT";
      return;
    }
    reload();
    return;
  }
  if (input.action == Command::Save) {
    save();
    return;
  }
  // A manual hold freezes the whole simulation clock. Relief resumes
  // dispatch while disqualifying the interrupted assignment.
  if (s.voyage.cockpit && s.line.jobs.task.pauses &&
      !s.voyage.flight.pilot.relief) {
    if (input.action == Command::Part || input.action == Command::Pause ||
        input.action == Command::Abandon)
      voyageAction(input.action);
    return;
  }
  s.yaw = angle(s.yaw + input.turn);
  s.pitch = std::clamp(s.pitch + input.tilt, -1.15, 1.15);
  if (!s.crossing) {
    Point forward{std::cos(s.yaw), std::sin(s.yaw)};
    Point delta =
        input.forward * forward + input.side * Point(forward.y, -forward.x);
    if (employment::Waterfront::driving(s.line.jobs.task)) {
      s.worksite.throttle(s.line.jobs.task, input.forward);
      auto pos = employment::Waterfront::origin +
                 s.worksite.vehicle(s.line.jobs.task.owner);
      s.feet = cityFrame().world(V(pos + Point(corridor.end(), platformY), 0));
    } else if (glm::length(delta) > 0)
      walk(.047 * delta / std::max(1., glm::length(delta)));
    if (input.action != Command::None)
      operate(input.action);
  }
  if (s.lift.moving()) {
    s.lift.tick();
    s.feet.z = campus.source.frame.origin.z + s.lift.height;
  }
  auto local = vehicle().local(s.feet);
  bool blocking = !s.rider && std::abs(local.x) < halfLength + .42 &&
                  std::abs(local.y) < halfWidth + .25;
  s.bus.step(site.bus, s.crossing || blocking);
  if (s.rider) {
    auto f = vehicle();
    s.rider->adjustSeat();
    if (s.crossing) {
      auto &room = site.rooms[s.bus.leg];
      auto out = room.world(room.local(site.bus.stops[s.bus.leg].platform));
      auto target = s.crossing > 0 ? V(doorX, 0, floorZ) : f.local(out);
      s.crossing += s.crossing > 0 ? -1 : 1;
      s.rider->local =
          glm::mix(s.stepFrom, target, 1. - std::abs(s.crossing) / 36.);
      s.feet = f.world(s.rider->local);
      if (!s.crossing && target.y < -halfWidth) {
        s.rider.reset();
        s.yaw = angle(s.yaw + heading(Point(f.axes[0])));
      }
    } else
      s.feet = f.world(s.rider->local);
  }
  transitStep();
  railStep();
  voyageStep();
  auto &l = s.line;
  auto q = site.rooms[1].local(Point(s.feet));
  l.service.intrusion =
      !s.rider && std::abs(q.x) < 3.2 && q.y >= 4.85 && q.y < 10.4;
  syncServices();
  if ((s.tick + 1) % 120 == 0) {
    auto allocation = power();
    s.chain.advance(1, allocation);
    s.civilization.advance(s.chain, allocation, s.journey.freight,
                           s.voyage.ship, air);
  }
  l.refresh(site.plant);
  l.step();
  ++s.tick;
  if (s.voyage.aboard())
    s.feet = travelFrame(s).world(s.voyage.local);
  if (s.journey.aboard != Train::None)
    s.feet = trainFeet(s);
  if (s.mobility.ride.aboard())
    s.feet = attachment(s).world(s.mobility.ride.local);
}
} // namespace omg::industrial
