#include "game/industrial/commute.hpp"
#include <format>
#include <iostream>
#include <numbers>
namespace omg::industrial {
using namespace transport;
using enum Command;
void Commute::civicLoop(unsigned index) {
  auto &s = state();
  auto &jobs = s.line.jobs;
  auto &t = jobs.task;

  auto press = [&](Command k) { step({.action = k}); };
  auto use = [&] { press(Use); };
  auto go = [&](double x, double y) {
    transitWalk({corridor.end() + x, platformY + y});
  };
  auto inside = [&](double x, double y) { transitWalk({x, y}); };
  auto walk = [&](double x, double y) {
    auto q = employment::Waterfront::origin + Point(x, y);
    go(q.x, q.y);
  };
  auto check = [&](bool valid) {
    if (!valid)
      throw std::runtime_error(std::format(
          "civic replay {} / {} / stage {} pay {} at tick {}", index, notice,
          unsigned(t.stage), jobs.ledger.wallet(), s.tick));
  };
  auto wait = [&](auto pred) {
    for (unsigned i = 0; i < 90000; i++) {
      if (pred())
        return;
      step({});
    }
    throw std::runtime_error("train missed on return");
  };
  auto look = [&](double x, double y, double pitch) {
    V dir = cityFrame().axes * V(x, y, 0);
    step({.turn =
              std::remainder(atan2(dir.y, dir.x) - s.yaw, 2 * std::numbers::pi),
          .tilt = pitch - s.pitch});
  };
  auto checkpoint = [&](std::string name) {
    auto saved = s;
    press(Save);
    std::filesystem::copy_file(
        slot_, slot_.string() + name,
        std::filesystem::copy_options::overwrite_existing);
    press(Load);
    check(saved == s);
  };
  auto start = [&] {
    use();
    press(Part);
    check(t.stage == employment::Stage::Reserved);
  };
  auto measure = [&] {
    press(Fixture);
    check(t.stage == employment::Stage::Clamped);
  };
  auto sign = [&] {
    press(Fixture);
    use();
    check(t.stage == employment::Stage::Settled);
  };
  auto drive = [&](int ticks) {
    for (int i = 0; i < ticks; ++i)
      step({1.});
  };
  switch (index) {
  case 0:
    for (unsigned i = 0; i <= 3; i++)
      railLoop(i);
    go(4, 7);
    go(1.66, 7);
    go(1.66, 26);
    go(2.07, 77);
    go(300, 77);
    walk(0, -22);
    press(Career);
    check(tradeMap);
    break;
  case 1:
    press(Career);
    walk(-8.3, -21.6);
    look(.903, 1, .202);
    press(Seat);
    break;
  case 2:
    press(Seat);
    walk(-8.3, -5.98);
    walk(304, -5.98);
    walk(304, 11);
    start();
    walk(311, 11);
    measure();
    walk(317, 11);
    use();
    walk(324, 11);
    sign();
    check(jobs.ledger.wallet() == 18000);
    press(Seat);
    break;
  case 3:
    press(Seat);
    walk(324, 6.25);
    walk(186, 6.25);
    walk(186, 16);
    walk(183, 16);
    walk(183, 20);
    start();
    walk(183, 25);
    measure();
    walk(183, 30);
    use();
    walk(183, 35);
    press(Offset);
    press(Fixture);
    check(t.retries == 1 && jobs.ledger.wallet() == 18000);
    press(Pause);
    checkpoint(".hold");
    press(Pause);
    press(Offset);
    walk(183, 30);
    measure();
    use();
    walk(183, 35);
    sign();
    check(jobs.ledger.wallet() == 68000);
    walk(183, 16);
    walk(183.57, 14.43);
    look(.161, 1, .072);
    break;
  case 4:
    walk(183.6, 16);
    walk(195.25, 16);
    walk(195.25, 24.);
    start();
    drive(88);
    measure();
    drive(167);
    checkpoint(".lift");
    drive(120);
    use();
    sign();
    check(jobs.ledger.wallet() == 73000);
    walk(196.5, 37);
    walk(196.5, 16);
    walk(186, 16);
    walk(186, 10);
    walk(211, -4);
    start();
    measure();
    drive(624);
    checkpoint(".truck");
    drive(543);
    use();
    sign();
    check(jobs.ledger.wallet() == 103000);
    walk(0, 10);
    start();
    measure();
    walk(55, 10);
    use();
    sign();
    check(jobs.ledger.wallet() == 105000);
    walk(55, -11);
    walk(204.64, -11.34);
    look(1, .697, .084);
    press(Receipts);
    break;
  case 5:
    press(Receipts);
    walk(81, -12);
    press(Water);
    check(!wet() && jobs.ledger.wallet() == 105000);
    look(.82, 1, .144);
    break;
  case 6:
    walk(198, -6.27);
    press(Sewer);
    check(wet() && jobs.ledger.wallet() == 105000);
    look(1, .423, .058);
    checkpoint(".street");
    break;
  case 7: {
    walk(194, -22);
    walk(0, -22);
    go(300, 77);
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
    check(visitedTiers == 31);
    press(Receipts);
    check(jobs.ledger.wallet() == 105000 && jobs.ledger.entries().size() == 5 &&
          s.chain.conserved() && s.civilization.conserved());
    for (unsigned i = 0; i < 15; i++)
      check(jobs.careers[i].qualified == (i >= 10));
    break;
  }
  default:
    throw std::logic_error("extra civic replay frame");
  }
  auto a = s.civilization.status();
  std::clog << "[Civilization] frame=" << index << " tiers=" << visitedTiers
            << " tick=" << s.tick << " hour=" << civicHour() << " wet=" << wet()
            << " batches=" << a.batches << " F2=" << a.rail.delivered
            << " C1=" << a.sea.delivered << " A1=" << a.air.delivered
            << " cents=" << jobs.ledger.wallet()
            << " receipts=" << jobs.ledger.entries().size() << '\n';
}
} // namespace omg::industrial
