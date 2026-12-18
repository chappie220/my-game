#include "engine/industry/line.hpp"
#include <cassert>
namespace omg::industry {
bool Stock::conserved() const {
  return __uint128_t(initial) + delivered ==
         __uint128_t(available) + reserved + inProgress + awaiting + rework +
             finished + scrap + shipped;
}
Line Line::open(const city::Plant &p) {
  if (!p.operational)
    throw std::logic_error("site has no commissioned plant");
  Line l;
  l.plant = p.id;
  l.service = {p.power.served, p.water.served, p.drain.served, true};
  return l;
}
void Line::refresh(const city::Plant &p) {
  assert(plant == p.id);
  auto &task = jobs.task;
  if (employment::fieldWork(task.owner))
    return;
  unsigned reasons =
      (task.pauses & bit(PauseReason::Manual)) | service.regional;
  auto add = [&](bool blocked, PauseReason reason) {
    if (blocked)
      reasons |= bit(reason);
  };
  add(service.power < p.power.demand, PauseReason::Power);
  add(service.water < p.water.demand, PauseReason::Water);
  add(service.sewage < p.drain.demand, PauseReason::Sewage);
  add(!service.freight, PauseReason::Freight);
  add(service.fault, PauseReason::Fault);
  add(service.intrusion, PauseReason::Intrusion);
  add(service.shutdown, PauseReason::Shutdown);
  add(!stock.available && task.stage == Stage::Claimed, PauseReason::Stockout);
  add(stock.finished >= stock.capacity, PauseReason::Full);
  task.pauses = reasons;
}
Result Line::act(Action action, const city::Plant &p, unsigned quality,
                 unsigned difficulty) {
  auto &t = jobs.task;
  auto &s = stock;
  refresh(p);
  if (employment::fieldWork(jobs.occupation))
    return Result::WrongStage;
  if (action == Action::Submit && t.stage == Stage::Settled)
    return Result::Duplicate;
  switch (action) {
  case Action::Claim:
    if (t.active() || jobs.occupation == employment::Occupation::BusDriver)
      return Result::WrongStage;
    jobs.claim(difficulty);
    part = fixture = 0;
    offsetMicrons = 0;
    robot = Robot::at(0);
    break;
  case Action::Pause:
    if (!t.active())
      return Result::WrongStage;
    t.pauses ^= bit(PauseReason::Manual);
    break;
  case Action::Deliver:
  case Action::Ship:
    if (!service.freight || service.shutdown ||
        (service.regional &
         (bit(PauseReason::Freight) | bit(PauseReason::Shutdown))))
      return Result::Blocked;
    if (action == Action::Deliver) {
      if (s.delivered >= UINT64_MAX - s.initial)
        throw std::overflow_error("delivery counter");
      ++s.delivered;
      ++s.available;
    } else {
      if (!s.finished)
        return Result::Blocked;
      --s.finished;
      ++s.shipped;
    }
    break;
  case Action::Abandon:
    if (!t.active())
      return Result::WrongStage;
    s.available += s.reserved;
    s.reserved = 0;
    s.scrap += s.inProgress + s.awaiting + s.rework;
    s.inProgress = s.awaiting = s.rework = 0;
    jobs.advance(Stage::Abandoned);
    t.pauses = 0;
    robot = Robot::at(0);
    break;
  case Action::SelectPart:
    if (t.stage != Stage::Claimed)
      return Result::WrongStage;
    part = part % 2 + 1;
    break;
  case Action::SelectFixture:
    if (t.stage != Stage::Reserved && t.stage != Stage::Rework)
      return Result::WrongStage;
    fixture = fixture % 2 + 1;
    break;
  case Action::Offset:
    if (t.stage != Stage::Reserved && t.stage != Stage::Rework)
      return Result::WrongStage;
    offsetMicrons = offsetMicrons ? 0 : 90;
    break;
  case Action::Reserve:
    if (t.stage != Stage::Claimed || !part)
      return Result::WrongStage;
    if (t.pauses)
      return Result::Blocked;
    --s.available;
    ++s.reserved;
    jobs.advance(Stage::Reserved);
    break;
  case Action::Clamp:
    if (t.stage != Stage::Reserved && t.stage != Stage::Rework)
      return Result::WrongStage;
    if (t.pauses)
      return Result::Blocked;
    if (!fixture || part != fixture)
      return Result::Mismatch;
    if (t.stage == Stage::Rework)
      --s.rework;
    else
      --s.reserved;
    ++s.inProgress;
    t.fasteners = 0;
    jobs.advance(Stage::Clamped);
    robot = Robot::at(0);
    break;
  case Action::Run:
    if (t.stage != Stage::Clamped)
      return Result::WrongStage;
    if (t.pauses)
      return Result::Blocked;
    jobs.advance(Stage::Running);
    break;
  case Action::Tighten:
    if (t.stage != Stage::Running ||
        t.owner != employment::Occupation::AutomotiveAssembler)
      return Result::WrongStage;
    if (t.pauses)
      return Result::Blocked;
    if (++t.fasteners == 4) {
      --s.inProgress;
      ++s.awaiting;
      jobs.advance(Stage::AwaitingInspection);
    }
    break;
  case Action::Submit:
    if (t.stage != Stage::AwaitingInspection)
      return Result::WrongStage;
    if (t.pauses)
      return Result::Blocked;
    if (std::abs(offsetMicrons) > 50 || !quality) {
      jobs.reject();
      --s.awaiting;
      ++s.rework;
      return Result::Rejected;
    }
    jobs.accept(quality);
    --s.awaiting;
    ++s.finished;
    refresh(p);
    return Result::Paid;
  }
  refresh(p);
  assert(s.conserved());
  return Result::Changed;
}
void Line::step() {
  auto &t = jobs.task;
  if (employment::fieldWork(t.owner) || t.stage != Stage::Running || t.pauses ||
      t.owner == employment::Occupation::AutomotiveAssembler)
    return;
  robot = Robot::at(robot.tick + 1);
  if (robot.tick == Robot::duration) {
    --stock.inProgress;
    ++stock.awaiting;
    jobs.advance(Stage::AwaitingInspection);
  }
}
} // namespace omg::industry
