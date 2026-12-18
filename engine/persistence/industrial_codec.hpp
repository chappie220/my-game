#pragma once
#include "engine/core/wide_integer.hpp"
#include "engine/persistence/industrial_state.hpp"
#include <cmath>
#include <type_traits>
namespace omg::planet::industrial_codec {
inline void check(bool ok) {
  if (!ok)
    throw std::runtime_error("invalid industrial world record");
}
template <class IO, class T>
void enumeration(IO &io, T &value, std::remove_const_t<T> last) {
  if constexpr (std::is_const_v<T>)
    io.row(unsigned(value));
  else
    value = T(io.count(unsigned(last)));
}
template <class IO, class State> void rows(IO &io, State &s, unsigned version) {
  bool campus = version >= 2;
  using namespace employment;
  constexpr bool write = std::is_const_v<State>;
  auto vec = [&](auto &v) { io.row(v.x, v.y, v.z); };
  io.row(s.layout, s.home, s.route, s.vehicle, s.tick);
  auto &b = s.bus;
  io.row(b.leg, b.ticks, b.distance, b.speed);
  enumeration(io, b.motion, transport::Motion::Braking);
  if constexpr (write)
    io.row(s.rider.has_value());
  else {
    bool aboard;
    io.get(aboard);
    if (aboard)
      s.rider.emplace();
  }
  if (s.rider) {
    vec(s.rider->local);
    io.row(s.rider->seated, s.rider->sitting);
    vec(s.rider->aisle);
  }
  io.row(s.crossing);
  vec(s.stepFrom);
  vec(s.feet);
  io.row(s.yaw, s.pitch, s.open[0], s.open[1]);
  auto &l = s.line;
  auto &a = l.stock;
  io.row(l.plant, a.initial, a.delivered, a.available, a.reserved, a.inProgress,
         a.awaiting, a.rework, a.finished, a.scrap, a.shipped, a.capacity);
  auto &u = l.service;
  io.row(u.power, u.water, u.sewage, u.freight, u.fault, u.intrusion,
         u.shutdown);
  io.row(l.part, l.fixture, l.offsetMicrons, l.robot.tick);
  for (auto &angle : l.robot.angles)
    io.row(angle);
  auto &j = l.jobs;
  io.row(j.player, j.nextSequence);
  enumeration(io, j.occupation,
              version >= 8   ? Occupation::Courier
              : version >= 7 ? Occupation::AirlinePilot
              : version >= 6 ? Occupation::HsrDriver
              : version >= 5 ? Occupation::MetroDriver
              : version >= 4 ? Occupation::MechanicalTechnician
              : version == 3 ? Occupation::LabResearcher
              : campus       ? Occupation::AutomotiveAssembler
                             : Occupation::BusDriver);
  for (unsigned i = 0; i < (version >= 8   ? 15u
                            : version >= 7 ? 10u
                            : version >= 6 ? 9u
                            : version >= 5 ? 8u
                            : version >= 4 ? 7u
                            : version == 3 ? 5u
                            : campus       ? 3u
                                           : 2u);
       i++) {
    auto &c = j.careers[i];
    io.row(c.qualified, c.xp, c.exams);
  }
  auto &t = j.task;
  io.row(t.instance, t.unit, t.quote.base, t.quote.difficulty, t.quote.skill,
         t.retries, t.quality, t.pauses);
  if constexpr (!write)
    if (version < 4 && t.instance)
      check(t.quote.difficulty == 10000);
  enumeration(io, t.stage, Stage::Abandoned);
  if (campus) {
    enumeration(io, t.owner,
                version >= 8   ? Occupation::Courier
                : version >= 7 ? Occupation::AirlinePilot
                : version >= 6 ? Occupation::HsrDriver
                : version >= 5 ? Occupation::MetroDriver
                : version >= 4 ? Occupation::MechanicalTechnician
                : version == 3 ? Occupation::LabResearcher
                               : Occupation::AutomotiveAssembler);
    io.row(t.fasteners);
  }
  if (version >= 3) {
    io.row(s.lift.level, s.lift.target, s.lift.height, s.miscalibrated);
    if constexpr (write) {
      io.row(s.mined.size());
      for (auto [id, count] : s.mined)
        io.row(id, count);
    } else
      for (unsigned n = io.count(100000); n; n--) {
        geology::Id id, count;
        io.row(id, count);
        check(id && count && s.mined.emplace(id, count).second);
      }
  }
  if (version >= 4) {
    auto &c = s.controls;
    io.row(c.brownout, c.pumpFault, c.waterCut, c.sewerCut, c.noTreatment,
           c.wasteFull, c.freightCut, c.shutdown, u.regional);
    io.row(s.inspection.readings[0], s.inspection.readings[1],
           s.inspection.readings[2], s.inspection.failedTest);
    auto &chain = s.chain;
    io.row(chain.ticks, chain.playerOre, chain.pendingOre, chain.mineOpen,
           chain.route.portal, chain.route.next, chain.market.demandBP);
    for (unsigned i = 0; i < economy::goods; i++) {
      auto &bin = chain.stock[i];
      io.row(bin.available, bin.reserved, bin.inProgress, bin.inTransit,
             bin.awaiting, bin.finished, bin.delivered, bin.scrap, bin.imported,
             bin.produced, bin.consumed);
      auto &truck = chain.route.trucks[i];
      io.row(truck.id, truck.lots, truck.eta, truck.price);
      auto &w = chain.work[i];
      enumeration(io, w.phase, industry::BatchPhase::Inspection);
      io.row(w.remaining, w.blockage);
    }
  }
  if (version >= 5) {
    auto &m = s.mobility;
    auto &passenger = m.ride;
    auto &d = m.duty;
    auto &rail = s.chain.rail;
    enumeration(io, passenger.line, transport::Service::Metro);
    io.row(passenger.vehicle, passenger.car, passenger.local.x,
           passenger.local.y, passenger.local.z);
    enumeration(io, d.line, transport::Service::Metro);
    io.row(d.start, d.legs, d.dispatched, m.delay2, m.delay3, m.delayM, m.card,
           m.transfers, m.paid);
    io.row(rail.tick, rail.manifest, rail.received, rail.delivered, rail.load);
  }
  if (version >= 6) {
    auto &journey = s.journey;
    auto &run = journey.duty;
    auto &cargo = journey.freight;
    enumeration(io, journey.aboard, transport::Train::Shuttle);
    io.row(journey.trainId, journey.local.x, journey.local.y, journey.local.z,
           journey.seated, journey.ticket, journey.cab, journey.localDelay);
    io.row(run.tick, run.authorized, run.limited, run.automaticStop,
           run.violation, run.returning, run.manualStop, run.error,
           run.fraction, run.governor);
    io.row(cargo.tick, cargo.waybill, cargo.received, cargo.exported,
           cargo.harborStock, cargo.load, cargo.staged);
  }
  if (version >= 7) {
    auto &v = s.voyage;
    auto &f = v.flight;
    auto &p = f.pilot;
    auto &ship = v.ship;
    enumeration(io, v.mode, transport::Carrier::AlpineBus);
    enumeration(io, v.pass, transport::Pass::Boarding);
    io.row(v.vehicle, v.local.x, v.local.y, v.local.z, v.seated, v.cockpit);
    io.row(f.tick, f.leg, f.running, p.assignment, p.relief, p.checks,
           p.penalty);
    io.row(ship.bill, ship.received, ship.elapsed, ship.delivered, ship.tons);
  }
  if (version >= 8) {
    s.civilization.rows(io);
    auto &w = s.worksite;
    enumeration(io, w.cargo, CargoClass::Oversize);
    io.row(w.mismatch, w.truck, w.fork);
  }
  if constexpr (write) {
    io.row(j.ledger.wallet(), j.ledger.payroll(), j.ledger.entries().size());
    for (auto &[key, entry] : j.ledger.entries())
      io.row(key.player, key.task, key.unit, entry.credit, entry.debit,
             entry.reversed);
  } else {
    economy::Cents balance, payroll;
    io.row(balance, payroll);
    auto count = io.count(300000);
    for (unsigned i = 0; i < count; i++) {
      economy::Key key;
      economy::Receipt r;
      io.row(key.player, key.task, key.unit, r.credit, r.debit, r.reversed);
      check(key.player == j.player && key.task < j.nextSequence &&
            key.unit == 1 && r.credit >= 0 && r.debit == -r.credit &&
            !j.ledger.entries().contains(key));
      j.ledger.post(key, r.credit);
      if (r.reversed)
        j.ledger.reverse(key);
    }
    check(balance == j.ledger.wallet() && payroll == j.ledger.payroll());
  }
}
inline void validate(const IndustrialState &s) {
  using namespace employment;
  using transport::Motion;
  auto &l = s.line;
  auto &a = l.stock;
  auto &j = l.jobs;
  auto &t = j.task;
  auto &b = s.bus;
  check(s.layout && s.home && s.route && s.vehicle && l.plant && j.player &&
        j.nextSequence > t.instance && t.unit == 1);
  check(b.leg < 2 && b.speed >= 0 && b.speed <= 6 && b.distance >= 0 &&
        b.distance < 1e6);
  check(b.motion == Motion::Dwell ? b.ticks < 900 : b.ticks < 54);
  if (b.motion <= Motion::Closing)
    check(!b.speed && !b.distance);
  check(std::abs(s.pitch) <= 1.3 && std::isfinite(s.yaw) &&
        glm::length(s.feet) < 1e7 && glm::length(s.stepFrom) < 5);
  check(s.crossing >= -36 && s.crossing <= 36 &&
        (!s.crossing || (s.rider && b.motion == Motion::Dwell)));
  if (s.rider) {
    auto &passenger = *s.rider;
    check(glm::length(passenger.local) < 5 &&
          passenger.sitting <= transport::sitDuration);
    if (passenger.sitting) {
      check(!s.crossing &&
            transport::cabinClear(city::Point(passenger.aisle)) &&
            passenger.aisle.z == transport::floorZ);
      auto target = glm::mix(passenger.aisle, passenger.seat(),
                             glm::smoothstep(0., double(transport::sitDuration),
                                             double(passenger.sitting)));
      check(glm::distance(passenger.local, target) < 1.e-8);
    } else if (!s.crossing)
      check(transport::cabinClear(city::Point(passenger.local)) &&
            passenger.local.z == transport::floorZ);
  }
  check(a.conserved() && a.initial <= UINT64_MAX - a.delivered && a.capacity &&
        a.finished <= a.capacity);
  auto &u = l.service;
  for (double n : {u.power, u.water, u.sewage})
    check(n >= 0 && std::isfinite(n));
  check(l.part <= 2 && l.fixture <= 2 &&
        (l.offsetMicrons == 0 || l.offsetMicrons == 90) && t.pauses < 4096 &&
        u.regional < 4096);
  check(l.robot.tick <= industry::Robot::duration &&
        l.robot == industry::Robot::at(l.robot.tick));
  auto lift = s.lift;
  check(lift.level >= -2 && lift.level <= 5 && lift.target >= -2 &&
        lift.target <= 5 && std::abs(lift.target - lift.level) <= 1);
  underground::Laboratory lab;
  auto ends = std::minmax({lab.z(lift.level), lab.z(lift.target)});
  check(lift.height >= ends.first && lift.height <= ends.second);
  if (lift.moving())
    check(!s.rider);
  check(s.chain.conserved() && s.chain.market.demandBP >= 5000 &&
        s.chain.market.demandBP <= 20000 &&
        s.chain.playerOre <= j.careers[3].qualified);
  for (auto &w : s.chain.work)
    check(w.blockage < 4096);
  for (auto reading : s.inspection.readings)
    check(reading <= 100000);
  if (t.owner == Occupation::Miner)
    check(t.stage != Stage::Rework && t.stage != Stage::Clamped && !t.retries);
  if (t.owner == Occupation::LabResearcher && t.stage == Stage::Settled)
    check(underground::scan(t.instance, s.miscalibrated).passes());
  if (technician(t.owner) && t.active()) {
    if (t.owner == Occupation::MechanicalTechnician)
      check(s.controls.pumpFault);
    const auto &log = s.inspection.readings;
    if (t.stage != Stage::Claimed)
      check(log[0]);
    if (t.stage == Stage::Clamped || t.stage == Stage::Running ||
        t.stage == Stage::AwaitingInspection)
      check(log[1]);
    if (t.stage == Stage::Running || t.stage == Stage::AwaitingInspection)
      check(log[2]);
  }
  bool field = fieldWork(t.owner);
  if (field)
    check(!a.reserved && !a.inProgress && !a.awaiting && !a.rework &&
          !(t.pauses & ~bit(PauseReason::Manual)) && t.instance);
  else
    check(a.reserved == (t.stage == Stage::Reserved) &&
          a.inProgress ==
              (t.stage == Stage::Running || t.stage == Stage::Clamped) &&
          a.awaiting == (t.stage == Stage::AwaitingInspection) &&
          a.rework == (t.stage == Stage::Rework));
  check(t.stage != Stage::Accepted &&
        (t.stage == Stage::Offered) == (t.instance == 0));
  auto &m = s.mobility;
  auto &v = s.voyage;
  auto &flight = v.flight;
  auto &pilot = flight.pilot;
  auto &ship = v.ship;
  bool flying = v.mode == transport::Carrier::Aircraft;
  check(flight.leg > 0 && flight.leg < UINT64_MAX && pilot.checks <= 15 &&
        (!flight.running || flying) && (!flight.tick || flying));
  check(ship.received <= ship.bill &&
        ship.bill - ship.received == unsigned(ship.tons > 0) &&
        ship.tons <= 12 && (!ship.elapsed || ship.bill) &&
        ship.delivered >= ship.received &&
        UInt128(ship.delivered) <= UInt128(ship.received) * 12);
  check(!v.cockpit ||
        (flying && !v.seated && v.local == transport::V(14.14, .421, 0)));
  check(!v.seated ||
        (flying && std::abs(v.local.y) == 1.43 && std::abs(v.local.x) <= 10));
  if (v.aboard()) {
    check(!s.rider && !m.ride.aboard() &&
          s.journey.aboard == transport::Train::None && v.vehicle &&
          v.local.z == (v.onBus() ? transport::floorZ : 0.));
    if (!v.cockpit && !v.seated)
      check(v.clear(city::Point(v.local)));
  } else
    check(!v.vehicle && v.local == transport::V{});
  if (t.owner == Occupation::AirlinePilot && t.active()) {
    check(flying && v.cockpit &&
          (t.stage == Stage::Running || t.stage == Stage::Rework));
    check((!pilot.relief || t.pauses) && pilot.penalty <= 631 &&
          (t.stage == Stage::Rework ? pilot.assignment == 0 && !pilot.relief
                                    : pilot.assignment == flight.leg));
  } else
    check(!v.cockpit && !pilot.assignment && !pilot.relief);
  auto &trip = s.journey;
  auto &run = trip.duty;
  auto &cargo = trip.freight;
  using transport::Train;
  check(s.civilization.conserved() && s.civilization.suppliedBy(s.chain) &&
        s.civilization.alpineSteel <= ship.delivered &&
        s.civilization.steps <= s.chain.ticks);
  check(s.worksite.truck >= 0 && s.worksite.truck <= 210 &&
        s.worksite.fork >= 0 && s.worksite.fork <= 13);
  check(cargo.received <= cargo.waybill &&
        cargo.waybill - cargo.received == unsigned(cargo.load > 0) &&
        cargo.load <= 6 && cargo.exported >= cargo.load &&
        UInt128(cargo.exported - cargo.load) ==
            UInt128(cargo.harborStock) + s.voyage.ship.delivered +
                s.voyage.ship.tons + s.civilization.harborSteel &&
        cargo.staged <= 6 &&
        UInt128(cargo.exported) + cargo.staged <=
            s.chain.bin(economy::Good::Steel).delivered);
  check(run.fraction >= 0 && run.fraction < 1 && run.governor >= 240 &&
        run.governor <= 300);
  check(trip.localDelay <= s.tick &&
        (!trip.ticket || trip.aboard == Train::None));
  check(trip.aboard != Train::F2 && run.error >= 0 && run.error < 15);
  if (trip.aboard == Train::None)
    check(!trip.trainId && !trip.seated && !trip.cab &&
          trip.local == transport::V{});
  else {
    check(!s.rider && !m.ride.aboard() && trip.trainId && !s.crossing);
    if (trip.cab)
      check(trip.aboard == Train::G101 && !trip.seated &&
            std::abs(trip.local.x) == 39 && trip.local.y == 0);
    else if (trip.seated)
      check(trip.train() && std::abs(trip.local.x) < 36 &&
            std::abs(trip.local.y) == 1.14);
    else
      check(trip.clear(city::Point(trip.local)));
    check(trip.local.z ==
          (trip.aboard == Train::Shuttle ? transport::floorZ : 0.));
  }
  if (run.driving(j))
    check(trip.cab && (t.stage == Stage::Running || t.stage == Stage::Rework));
  else
    check(!run.authorized && !trip.cab);
  auto &ride = m.ride;
  auto &d = m.duty;
  check(m.delay2 <= s.tick && m.delay3 <= s.tick && m.delayM <= s.tick &&
        m.card <= 10000);
  if (ride.aboard())
    check(!s.rider && !s.crossing && transport::interior(ride) &&
          ride.vehicle < (ride.line == transport::Service::Metro ? 1u : 2u));
  else
    check(ride == transport::Attachment{});
  check(d.legs <= 2 && (d.start == 0 || d.start == 2));
  if (driver(t.owner) && t.active()) {
    check(ride.line == d.line && ride.aboard() && d.legs < 2 &&
          (d.line == transport::Service::Metro) ==
              (t.owner == Occupation::MetroDriver));
    check((t.stage == Stage::Claimed && !d.dispatched && !d.legs) ||
          t.stage == Stage::Running);
  } else
    check(!d.dispatched);
  if (t.active())
    check(j.occupation == t.owner);
  bool assembling = t.owner == Occupation::AutomotiveAssembler;
  if (assembling) {
    check(l.robot.tick == 0 && t.fasteners <= 4);
    if (t.stage == Stage::Running)
      check(t.fasteners < 4);
    else if (t.stage == Stage::Rework || t.stage == Stage::Settled ||
             t.stage == Stage::AwaitingInspection)
      check(t.fasteners == 4);
    else if (t.stage != Stage::Abandoned)
      check(!t.fasteners);
  } else
    check(!t.fasteners);
  if (t.instance) {
    check(t.instance + 1 == j.nextSequence &&
          (t.owner != Occupation::TruckDriver
               ? t.quote.base == trade(t.owner).base
           : t.active()
               ? t.quote.base == freightQuote(s.worksite.cargo)
               : t.quote.base == freightQuote(CargoClass::Local) ||
                     t.quote.base == freightQuote(CargoClass::Industrial) ||
                     t.quote.base == freightQuote(CargoClass::Oversize)) &&
          t.quote.difficulty >= 5000 && t.quote.difficulty <= 23000);
    Career atClaim = j.careers[unsigned(t.owner)];
    if (t.stage == Stage::Settled) {
      check(atClaim.qualified > 0);
      --atClaim.qualified;
    }
    check(t.quote.skill == atClaim.skill());
  } else
    check(j.nextSequence == 1);
  if (!field && (t.stage == Stage::Reserved || t.stage == Stage::Clamped ||
                 t.stage == Stage::Rework))
    check(l.part != 0);
  if (!field && t.stage == Stage::Clamped)
    check(l.fixture == l.part);
  if (t.stage == Stage::Rework)
    check(t.retries > 0);
  if (t.stage != Stage::Settled)
    check(!t.quality);
  for (auto &career : j.careers)
    check(career.exams <= 255);
  auto units = j.ledger.entries().size();
  for (auto &career : j.careers)
    check(career.qualified <= units);
  check(j.careers[0].qualified + j.careers[2].qualified ==
        a.finished + a.shipped);
  std::uint64_t qualified = 0;
  for (auto &profile : j.careers)
    qualified += profile.qualified;
  check(qualified == units);
  if (!field && t.stage == Stage::Running)
    check(l.robot.tick < industry::Robot::duration && l.part &&
          l.part == l.fixture);
  if (t.stage == Stage::AwaitingInspection || t.stage == Stage::Rework ||
      t.stage == Stage::Settled)
    check(field || assembling || l.robot.tick == industry::Robot::duration);
  check((t.stage == Stage::Settled) == j.ledger.entries().contains(j.key()));
  if (t.stage == Stage::Settled)
    check(t.quality && j.ledger.entries().at(j.key()).credit ==
                           economy::piecework(t.quote, t.quality));
  for (auto &c : j.careers)
    check(c.xp == 10 * c.qualified);
}
} // namespace omg::planet::industrial_codec
