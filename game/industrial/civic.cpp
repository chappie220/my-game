#include "game/industrial/commute.hpp"
namespace omg::industrial {
using namespace employment;
bool Commute::inWaterfront() const {
  auto &s = state();
  return downtown() && !s.voyage.aboard() && !s.mobility.ride.aboard() &&
         s.journey.aboard == transport::Train::None &&
         urban().x > network.span && Waterfront::contains(waterfrontPoint());
}
double Commute::civicHour() const {
  return fmod(7.17 + state().tick / 216000., 24.);
}
bool Commute::wet() const {
  return state().tick >= 216000 && civicHour() >= 7 && civicHour() < 9;
}
void Commute::civicCommand(Command c) {
  using enum Command;
  auto &s = state();
  auto &jobs = s.line.jobs;
  auto &t = jobs.task;
  if (c == Career) {
    tradeMap = !tradeMap;
    return;
  }
  if (c == Seat) {
    craneView = !craneView;
    return;
  }
  if (t.active() && !waterfront(t.owner)) {
    notice = "COMPLETE EXISTING CONTRACT FIRST";
    return;
  }
  auto act = [&](WorkInput input) {
    notice = s.worksite.act(jobs, waterfrontPoint(), input);
  };
  switch (c) {
  case Use:
    act(!t.active()                            ? WorkInput::Claim
        : t.stage == Stage::AwaitingInspection ? WorkInput::Sign
                                               : WorkInput::Execute);
    break;
  case Part:
    act(WorkInput::Prepare);
    break;
  case Fixture:
    act(t.stage == Stage::Running ? WorkInput::Check : WorkInput::Measure);
    break;
  case Offset:
    act(WorkInput::Defect);
    break;
  case Pause:
    act(WorkInput::Pause);
    break;
  case Abandon:
    act(WorkInput::Cancel);
    break;
  default:
    notice = "TAB TRADE ATLAS";
    break;
  }
}
} // namespace omg::industrial
