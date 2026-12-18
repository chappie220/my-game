#include "game/industrial/commute.hpp"
#include <iostream>
#include <numbers>
namespace omg::industrial {
using namespace transport;
using enum Command;
void Commute::voyageLoop(unsigned index) {
  auto &s = state();
  auto &v = s.voyage;
  auto &f = v.flight;
  auto &jobs = s.line.jobs;
  auto press = [&](Command cmd) { step({.action = cmd}); };
  auto use = [&] { press(Use); };
  auto go = [&](double x, double y) {
    transitWalk({corridor.end() + x, platformY + y});
  };
  auto inside = [&](double x, double y) { transitWalk({x, y}); };
  auto walkField = [&](bool far, double x, double y) {
    auto q = air.field(far).world({x, y, 0});
    go(q.x, q.y);
  };
  auto pose = [&]() { return air.pose(f.tick, f.returning()); };
  auto check = [&](bool ok) {
    if (!ok)
      throw std::runtime_error("global input failed " + std::to_string(index) +
                               " " + notice + " clock " +
                               std::to_string(f.tick) + " at tick " +
                               std::to_string(s.tick));
  };
  auto wait = [&](auto pred) {
    for (int i = 0; i < 330000; i++) {
      if (pred())
        return;
      step({});
    }
    throw std::runtime_error("global wait failed " + std::to_string(index) +
                             " " + notice + " clock " + std::to_string(f.tick) +
                             " at tick " + std::to_string(s.tick));
  };
  auto look = [&](double x, double y, double pitch) {
    V dir = v.aboard() ? V(x, y, 0) : cityFrame().axes * V(x, y, 0);
    step({.turn =
              std::remainder(atan2(dir.y, dir.x) - s.yaw, 2 * std::numbers::pi),
          .tilt = pitch - s.pitch});
  };
  auto checkpoint = [&](std::string name) {
    auto saved = s;
    auto before = pose();
    press(Save);
    std::filesystem::copy_file(
        slot_, slot_.string() + name,
        std::filesystem::copy_options::overwrite_existing);
    press(Load);
    auto after = pose();
    check(s == saved && before.phase == after.phase &&
          before.body.origin == after.body.origin &&
          before.speed == after.speed);
    std::clog << "[Air resume] " << name << " leg=" << f.leg
              << " height=" << after.altitude << " speed=" << after.speed
              << " clock=" << f.tick << '\n';
  };
  auto gate = [&](bool far) {
    walkField(far, 0, -99);
    walkField(far, 0, -61);
    use();
    check(v.pass == Pass::Checked);
    walkField(far, 0, -49);
    walkField(far, 12, -49);
    use();
    check(v.pass == Pass::Boarding);
    walkField(far, 12, -2.36);
    use();
    check(v.mode == Carrier::Aircraft);
    inside(12, 0);
  };
  auto exit = [&](bool far) {
    inside(12, 0);
    inside(12, -1.74);
    use();
    check(!v.aboard());
    walkField(far, 12, -49);
    walkField(far, 0, -49);
    walkField(far, 0, -104);
  };
  auto fastUntil = [&](auto pred) {
    if (!fast)
      press(Power);
    wait(pred);
    press(Power);
  };
  switch (index) {
  case 0:
    for (unsigned i = 0; i <= 3; i++)
      railLoop(i);
    go(4, 7);
    go(1.66, 7);
    go(1.66, 26);
    go(2.07, 93);
    wait([&] { return s.tick % 24000 == 160; });
    use();
    check(v.mode == Carrier::Bus);
    fastUntil([&] { return s.tick % 24000 >= 12140; });
    use();
    check(!v.aboard());
    go(17.93, 1717);
    walkField(false, 0, -133);
    gate(false);
    press(Offset);
    break;
  case 1:
    press(Offset);
    inside(-3.72, 0);
    look(.9, 1., -.21);
    press(Seat);
    check(v.seated);
    use();
    check(f.running);
    fastUntil([&] { return f.tick >= air.liftoff + 190; });
    press(Offset);
    break;
  case 2:
    press(Offset);
    fastUntil([&] { return f.tick >= air.liftoff + 12400; });
    checkpoint(".climb");
    fastUntil([&] {
      return pose().phase == FlightPhase::Cruise &&
             pose().distance > air.length - air.ocean * .55;
    });
    check(!jobs.ledger.wallet() && !jobs.careers[9].qualified);
    checkpoint(".cruise");
    press(Seat);
    inside(-3.78, 0);
    look(1., .434, -.14);
    break;
  case 3:
    press(Seat);
    fastUntil([&] { return pose().phase == FlightPhase::Approach; });
    checkpoint(".approach");
    fastUntil([&] { return !f.running; });
    press(Seat);
    exit(true);
    walkField(true, 10, -129);
    wait([&] { return s.tick % 24000 == 160; });
    look(.318, -1, .086);
    break;
  case 4: {
    walkField(true, -8., -129.);
    walkField(true, -8., -116.07);
    use();
    check(v.mode == Carrier::AlpineBus);
    fastUntil([&] { return s.tick % 24000 >= 12120; });
    use();
    check(!v.aboard());
    use();
    check(v.mode == Carrier::AlpineBus);
    fastUntil([&] { return air.busOpen(s.tick) && s.tick % 24000 < 900; });
    use();
    check(!v.aboard());
    walkField(true, 0, -116.07);
    gate(true);
    inside(13.26, 0);
    press(Career);
    check(v.cockpit);
    use();
    check(f.running);
    fastUntil([&] {
      return pose().phase == FlightPhase::Roll && pose().speed >= 65;
    });
    press(Fixture);
    fastUntil([&] { return pose().phase == FlightPhase::Cruise; });
    press(Fixture);
    press(Pause);
    auto stopped = s.tick;
    for (int i = 0; i < 41; ++i)
      step({});
    check(s.tick == stopped && jobs.task.pauses);
    press(Pause);
    checkpoint(".pilot");
    fastUntil([&] {
      return pose().phase == FlightPhase::Approach && pose().altitude <= 300;
    });
    press(Fixture);
    wait([&] { return pose().altitude < 41; });
    look(1, 0, -.223);
    break;
  }
  case 5:
    wait([&] { return pose().altitude <= 12; });
    press(Fixture);
    fastUntil([&] { return !f.running; });
    use();
    check(!v.cockpit && jobs.ledger.wallet() == 600000 &&
          jobs.careers[9].qualified == 1);
    exit(false);
    walkField(false, 17.93, -104);
    go(17.93, 1717);
    wait([&] { return s.tick % 24000 == 12140; });
    use();
    check(v.mode == Carrier::Bus);
    fastUntil([&] { return air.busOpen(s.tick) && s.tick % 24000 < 980; });
    use();
    check(!v.aboard());
    go(2.07, 77);
    go(755, 77);
    go(755, -61);
    use();
    check(v.ship.tons > 0);
    go(767.65, -12.3);
    look(.49, -1, .218);
    break;
  case 6:
    go(755, -52);
    go(755, 72);
    go(788, 72);
    wait([&] { return s.tick % (2 * Seaway::leg) == 80; });
    use();
    check(v.mode == Carrier::Ferry);
    inside(0, 0);
    wait([&] { return s.tick % (2 * Seaway::leg) > Seaway::dwell + 2630; });
    checkpoint(".ferry");
    press(Offset);
    break;
  case 7: {
    press(Offset);
    inside(17.6, 0);
    wait([&] { return s.tick % (2 * Seaway::leg) == Seaway::leg + 100; });
    use();
    check(!v.aboard());
    go(1770, 72);
    go(1748, 72);
    wait([&] { return s.tick % (2 * Seaway::leg) == Seaway::leg + 1160; });
    use();
    check(v.mode == Carrier::Ferry);
    inside(-17.6, 0);
    wait([&] { return s.tick % (2 * Seaway::leg) == 100; });
    use();
    check(!v.aboard());
    go(88, 72);
    go(88, 30);
    go(1.66, 30);
    go(1.66, 19);
    use();
    go(1.66, 6);
    go(4, 6);
    go(4, 2.46);
    wait([&] {
      auto m = s.journey.duty.motion(corridor.express);
      return m.open() && m.returning;
    });
    use();
    check(s.journey.aboard == Train::G101);
    inside(4, 0);
    inside(-20, 0);
    inside(-20, 1.1);
    wait([&] {
      auto m = s.journey.duty.motion(corridor.express);
      return m.open() && !m.returning;
    });
    use();
    check(s.journey.aboard == Train::None);
    returnHome();
    checkpoint(".paid");
    press(Receipts);
    check(jobs.ledger.entries().size() == 1 && s.chain.conserved());
    break;
  }
  default:
    throw std::logic_error("unknown global capture");
  }
  std::clog << "[Voyage] frame=" << index << " tick=" << s.tick
            << " km=" << air.length / 1000 << " ocean=" << air.ocean / 1000
            << " phase=" << unsigned(pose().phase) << " z=" << pose().altitude
            << " cargo=" << v.ship.tons << " cents=" << jobs.ledger.wallet()
            << " qualified=" << jobs.careers[9].qualified
            << " checks=" << f.pilot.checks << '\n';
}
} // namespace omg::industrial
