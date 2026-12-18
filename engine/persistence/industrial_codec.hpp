#pragma once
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
template <class IO, class State> void rows(IO &io, State &s) {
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
  enumeration(io, j.occupation, Occupation::BusDriver);
  for (auto &c : j.careers)
    io.row(c.qualified, c.xp, c.exams);
  auto &t = j.task;
  io.row(t.instance, t.unit, t.quote.base, t.quote.difficulty, t.quote.skill,
         t.retries, t.quality, t.pauses);
  enumeration(io, t.stage, Stage::Abandoned);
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
        (l.offsetMicrons == 0 || l.offsetMicrons == 90) && t.pauses < 1024);
  check(l.robot.tick <= industry::Robot::duration &&
        l.robot == industry::Robot::at(l.robot.tick));
  check(a.reserved == (t.stage == Stage::Reserved) &&
        a.inProgress ==
            (t.stage == Stage::Running || t.stage == Stage::Clamped) &&
        a.awaiting == (t.stage == Stage::AwaitingInspection) &&
        a.rework == (t.stage == Stage::Rework));
  check(t.stage != Stage::Accepted &&
        (t.stage == Stage::Offered) == (t.instance == 0));
  if (t.active())
    check(j.occupation == Occupation::IndustrialRobotOperator);
  if (t.instance) {
    check(t.instance + 1 == j.nextSequence &&
          t.quote.base == robotOperator.base && t.quote.difficulty == 10000);
    Career atClaim = j.careers[0];
    if (t.stage == Stage::Settled) {
      check(atClaim.qualified > 0);
      --atClaim.qualified;
    }
    check(t.quote.skill == atClaim.skill());
  } else
    check(j.nextSequence == 1);
  if (t.stage == Stage::Reserved || t.stage == Stage::Clamped ||
      t.stage == Stage::Rework)
    check(l.part != 0);
  if (t.stage == Stage::Clamped)
    check(l.fixture == l.part);
  if (t.stage == Stage::Rework)
    check(t.retries > 0);
  if (t.stage != Stage::Settled)
    check(!t.quality);
  for (auto &career : j.careers)
    check(career.exams <= 255);
  check(j.careers[0].qualified == a.finished + a.shipped);
  if (t.stage == Stage::Running)
    check(l.robot.tick < industry::Robot::duration && l.part &&
          l.part == l.fixture);
  if (t.stage == Stage::AwaitingInspection || t.stage == Stage::Rework ||
      t.stage == Stage::Settled)
    check(l.robot.tick == industry::Robot::duration);
  check((t.stage == Stage::Settled) == j.ledger.entries().contains(j.key()));
  if (t.stage == Stage::Settled)
    check(t.quality && j.ledger.entries().at(j.key()).credit ==
                           economy::piecework(t.quote, t.quality));
  check(j.careers[0].qualified == j.ledger.entries().size() &&
        j.careers[0].xp == 10 * j.careers[0].qualified);
}
} // namespace omg::planet::industrial_codec
