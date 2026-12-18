#include "engine/architecture/power_site.hpp"
#include "game/industrial/commute.hpp"
#include <format>
#include <iostream>
#include <numbers>
namespace omg::industrial {
namespace parcel = architecture::powerSite;
using enum Command;
using enum employment::Station;
using enum employment::Occupation;
bool Commute::atPower() const {
  return !state().rider && parcel::contains(position());
}
energy::Allocation Commute::power() const {
  auto &s = state();
  return distribution.run(site.plant, s.controls, s.chain.load());
}
void Commute::syncServices() {
  auto &s = state();
  s.line.service.regional = power().reasons;
}
std::optional<employment::Station> Commute::station() const {
  auto q = parcel::local(position());
  for (auto [station, p] : {std::pair{Switchyard, Point(7, 10)},
                            {Cooling, Point(6, 23.8)},
                            {Turbine, Point(-9, 26)},
                            {Pump, Point(-5, 28)},
                            {Control, Point(-5.9, 38.5)}})
    if (distance(q, p) < 1.85)
      return station;
  return {};
}
void Commute::dispatch(Command cmd) {
  auto at = station();
  auto &s = state();
  auto &c = s.controls;
  auto &j = s.line.jobs;
  auto &t = j.task;
  if (!at) {
    notice = "APPROACH INSPECTION POINT";
    return;
  }
  if (cmd == Career) {
    auto job = *at == Pump ? MechanicalTechnician : PowerPlantTechnician;
    notice = j.switchTo(job) ? std::string(employment::catalog[unsigned(job)])
                             : "FINISH OR ABANDON";
    return;
  }
  if (*at == Control) {
    if (cmd == Fault)
      c.shutdown = !c.shutdown;
    if (cmd == Power)
      c.brownout = !c.brownout;
    if (cmd == Water)
      c.waterCut = !c.waterCut;
    if (cmd == Sewer)
      c.sewerCut = !c.sewerCut;
    if (cmd == Freight)
      c.freightCut = !c.freightCut;
    if (cmd == Deliver)
      c.noTreatment = !c.noTreatment;
    if (cmd == Ship)
      c.wasteFull = !c.wasteFull;
    if (cmd == Part)
      s.chain.mineOpen = !s.chain.mineOpen;
    if (cmd == Fixture)
      s.chain.market.demandBP =
          s.chain.market.demandBP == 10000 ? 11500 : 10000;
  }
  if (cmd == Fault && *at == Pump)
    c.pumpFault = true;
  if (t.active() && employment::technician(t.owner)) {
    if (cmd == Pause)
      t.pauses ^= employment::bit(employment::PauseReason::Manual);
    if (cmd == Abandon) {
      j.advance(employment::Stage::Abandoned);
      t.pauses = 0;
      notice = "ABANDONED";
      return;
    }
    if (cmd == Offset)
      s.inspection.failedTest = !s.inspection.failedTest;
  }
  if (cmd == Use) {
    auto wasActive = t.active();
    notice = s.inspection.use(*at, j, c, s.chain, power());
    if (wasActive && t.stage == employment::Stage::Settled && !slot_.empty()) {
      syncServices();
      save();
      auto cents = j.ledger.entries().at(j.key()).credit;
      notice = std::format("ACCEPTED +{}.{:02}", cents / 100, cents % 100);
    }
  }
}
void Commute::energyLoop(unsigned index) {
  auto &s = state();
  auto &j = s.line.jobs;
  auto walk = [&](Point target) {
    for (int i = 0; i < 7000; i++) {
      Point delta = target - position();
      if (length(delta) < .008)
        return;
      auto d = campus.source.frame.axes * V(delta, 0);
      step({std::min(1., length(delta) / .047), 0,
            std::remainder(atan2(d.y, d.x) - s.yaw, 2 * std::numbers::pi), 0});
    }
    throw std::runtime_error(std::format("energy route blocked {},{} -> {},{}",
                                         position().x, position().y, target.x,
                                         target.y));
  };
  auto go = [&](double x, double y) { walk(parcel::origin - Point{x, y}); };
  auto look = [&](double x, double y, double tilt) {
    auto d = campus.source.frame.axes * V(-x, -y, 0);
    step({.turn = std::remainder(atan2(d.y, d.x) - s.yaw, 2 * std::numbers::pi),
          .tilt = tilt - s.pitch});
  };
  auto press = [&](Command cmd) { step({.action = cmd}); };
  auto series = [&](std::initializer_list<Command> commands) {
    for (auto cmd : commands)
      press(cmd);
  };
  auto checkpoint = [&] {
    auto prev = s;
    series({Save, Load});
    if (s != prev)
      throw std::runtime_error("M4 resume mismatch");
  };
  switch (index) {
  case 0: {
    for (unsigned n = 0; n <= 4; n++)
      explore(n);
    auto x = field.mine.drift.portal.x;
    walk({x, 31.45});
    series({Use, Use});
    walk({x, 26});
    walk({parcel::origin.x, 26});
    go(2.12, .38);
    look(-.061, 1, .321);
    if (j.ledger.wallet() != 12000 || s.chain.playerOre != 1 ||
        s.chain.pendingOre || !s.chain.bin(economy::Good::Steel).produced)
      throw std::runtime_error("cart not dispatched");
    break;
  }
  case 1:
    go(7, 10);
    series({Career, Use, Use});
    go(5.68, 8.08);
    look(.426, 1, .245);
    break;
  case 2:
    go(1.45, 10);
    go(1.45, 23.8);
    go(6, 23.8);
    press(Use);
    go(1.45, 23.8);
    go(1.45, 14.4);
    go(-7, 14.4);
    go(-7, 21);
    go(-9, 26);
    press(Use);
    go(-6.1, 21.4);
    look(-.716, 1, .22);
    break;
  case 3:
    go(-6, 33);
    go(-5.9, 38.5);
    press(Use);
    checkpoint();
    go(-6, 35.1);
    look(.01, 1, .032);
    break;
  case 4: {
    go(-5.9, 38.5);
    press(Power);
    for (int i = 0; i < 122; i++)
      step({});
    checkpoint();
    if (power().balance.state != energy::State::Brownout ||
        !(s.line.service.regional &
          employment::bit(employment::PauseReason::Power)))
      throw std::runtime_error("brownout did not propagate");
    go(-6, 36.7);
    look(-.16, 1, .082);
    break;
  }
  case 5:
    go(-5.9, 38.5);
    press(Use);
    if (j.ledger.wallet() != 37000 || s.controls.brownout)
      throw std::runtime_error("checklist not paid " + notice);
    go(-6, 33);
    go(-6.58, 28.71);
    series({Fault, Career, Use, Use, Use, Offset, Use, Use, Use});
    if (j.task.stage != employment::Stage::Rework)
      throw std::runtime_error("failed verification not rejected");
    series({Pause, Pause, Use, Use, Use});
    checkpoint();
    look(1, -.487, .034);
    break;
  case 6:
    press(Use);
    if (j.ledger.wallet() != 67000 || s.controls.pumpFault || power().reasons)
      throw std::runtime_error("repair not paid " + notice);
    go(-7, 23);
    go(-7, 10);
    go(19.63, 7.19);
    look(.657, 1, .151);
    break;
  case 7:
    go(0, 1);
    walk({parcel::origin.x, 26});
    walk({13.6, 26});
    walk({13.6, -2.33});
    walk({0, -2.33});
    replay(7);
    checkpoint();
    press(Receipts);
    if (!s.chain.conserved() || j.ledger.entries().size() != 3)
      throw std::runtime_error("regional reconciliation failed");
    break;
  default:
    throw std::logic_error("invalid energy frame");
  }
  std::clog << "[Energy] frame=" << index << " MW=" << power().balance.generated
            << " pause=" << s.line.service.regional
            << " ore=" << s.chain.playerOre
            << " steel=" << s.chain.bin(economy::Good::Steel).produced
            << " cents=" << j.ledger.wallet()
            << " receipts=" << j.ledger.entries().size() << '\n';
}
} // namespace omg::industrial
