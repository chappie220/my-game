#include "game/industrial/commute.hpp"
#include <format>
#include <iostream>
#include <numbers>
namespace omg::industrial {
using enum employment::Stage;
using enum employment::Occupation;
using enum Command;
void Commute::fieldAction(Command cmd) {
  auto &s = state();
  auto &j = s.line.jobs;
  auto &t = j.task;
  auto &lift = s.lift;
  auto q = position();
  auto lab = q - Point(field.lab.lobby);
  if (field.lab.cabin(lab) && (cmd == Deliver || cmd == Ship)) {
    if (!lift.moving()) {
      int next = lift.level + (cmd == Ship ? 1 : -1);
      if (next >= -2 && next <= 5)
        lift.target = next;
      notice = std::string(field.lab.labels[lift.target + 2]);
    }
    return;
  }
  if (cmd == Pause && t.active() && employment::fieldWork(t.owner)) {
    t.pauses ^= employment::bit(employment::PauseReason::Manual);
    notice = t.pauses ? "PAUSED" : "RESUMED";
    return;
  }
  if (cmd == Abandon && t.active() && employment::fieldWork(t.owner)) {
    j.advance(Abandoned);
    t.pauses = 0;
    notice = "ORDER CANCELLED";
    return;
  }
  if (lift.moving() || (t.active() && t.pauses))
    return;
  auto mine = q - Point(field.mine.drift.portal);
  bool face = std::abs(mine.x) < 1.55 && mine.y >= 26 && mine.y <= 28.5;
  bool pad = std::abs(mine.x) < 1.6 && mine.y < -5.8 && mine.y > -7.3;
  bool terminal = lift.level == 4 && length(lab - Point{2.45, 4.7}) < 2.;
  if (!(face || pad || terminal)) {
    notice = "MOVE TO WORKSTATION";
    return;
  }
  auto job = terminal ? LabResearcher : Miner;
  if (cmd == Career) {
    if (j.switchTo(job))
      notice = employment::catalog[unsigned(job)];
    else
      notice = "FINISH OR ABANDON FIRST";
    return;
  }
  if (j.occupation != job) {
    notice = "TAB SELECT TRADE";
    return;
  }
  if (cmd == Offset && terminal && (t.stage == Reserved || t.stage == Rework)) {
    s.miscalibrated = !s.miscalibrated;
    notice = s.miscalibrated ? "BIAS +90" : "REFERENCE ZERO";
    return;
  }
  if (cmd != Use)
    return;
  if (!t.active()) {
    if (pad) {
      notice = "COLLECT CART AT FACE";
      return;
    }
    auto good = terminal ? economy::Good::Computers : economy::Good::Ore;
    j.claim(
        economy::offerBP(s.chain.market, good, s.chain.bin(good).available));
    s.miscalibrated = false;
    notice = "CLAIMED";
    return;
  }
  if (face && t.stage == Claimed) {
    if (!field.mine.seam.extract(s.mined, 1)) {
      notice = "DEPLETED";
      return;
    }
    j.advance(Reserved);
    notice = "ORE CUT / LOAD CART";
    return;
  }
  if (face && t.stage == Reserved) {
    j.advance(Clamped);
    j.advance(Running);
    notice = "HAUL TO PORTAL";
    return;
  }
  if (pad && t.stage == Running) {
    j.advance(AwaitingInspection);
    notice = "WEIGHBRIDGE OK";
    return;
  }
  if (terminal) {
    switch (t.stage) {
    case Claimed:
      j.advance(Reserved);
      notice = "SAMPLE AX17 VERIFIED";
      return;
    case Reserved:
    case Rework:
      j.advance(Clamped);
      notice = "REFERENCE LOCKED";
      return;
    case Clamped:
      j.advance(Running);
      notice = "SPECTRUM ACQUIRED";
      return;
    case Running:
      j.advance(AwaitingInspection);
      notice = "REPORT GENERATED";
      return;
    default:
      break;
    }
  }
  if ((pad || terminal) && t.stage == AwaitingInspection) {
    if (terminal && !underground::scan(t.instance, s.miscalibrated).passes()) {
      j.reject();
      notice = "OUT OF SPEC / O RESET";
      return;
    }
    auto receipt = j.accept(10000);
    if (pad)
      s.chain.deliverCart();
    if (!slot_.empty())
      save();
    notice = std::format("PAID +{}.{:02}", receipt.credit / 100,
                         receipt.credit % 100);
  }
}
void Commute::explore(unsigned index) {
  auto &s = state();
  auto &jobs = s.line.jobs;
  auto press = [&](Command cmd) { step({.action = cmd}); };
  auto aim = [&](Point v, double pitch) {
    auto d = campus.source.frame.axes * V(v, 0);
    step({.turn = std::remainder(atan2(d.y, d.x) - s.yaw, 2 * std::numbers::pi),
          .tilt = pitch - s.pitch});
  };
  auto walk = [&](Point goal) {
    for (int i = 0; i < 7000; i++) {
      Point delta = goal - position();
      auto dist = length(delta);
      if (dist < .006)
        return;
      auto d = campus.source.frame.axes * V(delta, 0);
      step({std::min(1., dist / .047), 0,
            std::remainder(atan2(d.y, d.x) - s.yaw, 2 * std::numbers::pi), 0});
    }
    auto p = position();
    throw std::runtime_error(
        std::format("field walk {} stalled {} {} toward {} {}", index, p.x, p.y,
                    goal.x, goal.y));
  };
  auto ride = [&](int level) {
    for (int n = 0; n < 8 && s.lift.level != level; n++) {
      press(s.lift.level < level ? Ship : Deliver);
      for (int i = 0; i < 300 && s.lift.moving(); i++)
        step({});
    }
    if (s.lift.level != level)
      throw std::runtime_error("lift did not arrive");
  };
  auto checkpoint = [&]() {
    auto before = s;
    press(Save);
    press(Load);
    if (s != before)
      throw std::runtime_error("field restore mismatch");
  };
  auto x = field.mine.drift.portal.x;
  auto lab = Point(field.lab.lobby);
  if (!index) {
    for (unsigned i = 0; i <= 3; i++)
      replay(i);
    walk({0, -2.33});
    walk({13.6, -2.33});
    walk({13.6, 26});
  }
  if (index >= 1 && index <= 3)
    walk({field.routes[index - 1].portal.x, 26});
  if (index < 3) {
    auto entrance = Point(field.routes[index].portal);
    walk({entrance.x, 26});
    walk(entrance + Point(0, index == 1 ? 14. : 16.));
    aim({index == 1 ? .39 : -.19, 1}, index == 1 ? .05 : .098);
  } else if (index == 3) {
    walk({x, 26});
    walk({x - 2., 21.6});
    aim({.136, 1}, .245);
  } else if (index == 4) {
    walk({x, 26});
    walk({x, 65});
    press(Career);
    press(Use);
    press(Use);
    checkpoint();
    press(Use);
    walk({x - 1.061, 60.5});
    aim({.316, 1}, -.142);
  } else if (index == 5) {
    walk({x, 31.45});
    press(Use);
    press(Use);
    checkpoint();
    if (jobs.ledger.wallet() != 12000)
      throw std::runtime_error("cart settlement: " + notice);
    walk({x, 26});
    walk({x + 11.95, 26});
    walk({x + 11.95, 37.});
    walk({x + 11.95, 26});
    walk({lab.x - 4.72, 21.18});
    aim({.222, 1}, .299);
  } else if (index == 6) {
    walk({lab.x, 26});
    walk(lab + Point(0, 9));
    auto visit = [&](int destination) {
      ride(destination);
      walk(lab + Point(0, 4));
      walk(lab + Point(0, 9));
    };
    visit(-2);
    visit(-1);
    ride(0);
    walk(lab + Point(0, 2));
    walk(lab + Point(-10.5, 2));
    walk(lab + Point(-10.5, 16));
    if (s.lift.level != -1)
      throw std::runtime_error("L2 stair landing missed");
    walk(lab + Point(-10.5, 2));
    walk(lab + Point(0, 2));
    walk(lab + Point(0, 9));
    visit(1);
    visit(2);
    press(Ship);
    for (int i = 0; i < 48; i++)
      step({});
    if (!s.lift.moving())
      throw std::runtime_error("expected in-flight lift");
    checkpoint();
    for (int i = 0; i < 300 && s.lift.moving(); i++)
      step({});
    if (s.lift.level != 3)
      throw std::runtime_error("lift recovery");
    checkpoint();
    walk(lab + Point(0, 5));
    walk(lab + Point(-2.5, 5));
    walk(lab + Point(-3.664, 11.168));
    aim({.587, 1}, .247);
  } else {
    walk(lab + Point(-2.5, 5));
    walk(lab + Point(0, 5));
    walk(lab + Point(0, 9));
    ride(5);
    walk(lab + Point(0, 4));
    walk(lab + Point(0, 9));
    ride(4);
    walk(lab + Point(0, 4.5));
    walk(lab + Point(2.51, 4.06));
    for (auto c : {Career, Use, Use, Offset, Use, Use, Use, Use})
      press(c);
    if (jobs.task.stage != Rework || jobs.ledger.wallet() != 12000)
      throw std::runtime_error("report should be rejected: " + notice);
    checkpoint();
    for (auto c : {Offset, Use, Use, Use, Use})
      press(c);
    if (jobs.ledger.wallet() != 92000 || jobs.ledger.entries().size() != 2)
      throw std::runtime_error("report payout: " + notice);
    aim({.18, 1}, .018);
  }
  std::clog << "[Underground] frame=" << index << " tick=" << s.tick
            << " level=" << s.lift.level
            << " reserve=" << field.mine.seam.remaining(s.mined)
            << " cents=" << jobs.ledger.wallet()
            << " receipts=" << jobs.ledger.entries().size() << '\n';
}
} // namespace omg::industrial
