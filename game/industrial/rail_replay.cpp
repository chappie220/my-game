#include "game/industrial/commute.hpp"
#include <iostream>
#include <numbers>
namespace omg::industrial {
using namespace transport;
using enum Train;
void Commute::returnHome() {
  auto end = network.metro.x[2];
  auto go = [&](double x, double y) { transitWalk({x, y}); };
  auto way = [&](double x, double y) { go(corridor.start + x, platformY + y); };
  auto use = [&] { step({.action = Command::Use}); };
  way(-20, 6);
  way(1.66, 6);
  way(1.66, 28);
  go(end + 16, 12.9);
  transitWalk(network.stop(Service::B3, 2));
  transitWait(Service::B3, 2);
  use();
  transitWait(Service::B3, 0);
  use();
  go(154, -12.5);
  go(154, 0);
  go(47, 0);
  go(5, 0);
  transitWalk(network.gateway - Point(13.6, 26));
  transitWalk(network.gateway - Point(13.6, -2.33));
  transitWalk(network.gateway - Point(0, -2.33));
  replay(7);
}
void Commute::railLoop(unsigned index) {
  auto &s = state();
  auto &j = s.journey;
  auto &jobs = s.line.jobs;
  auto motion = [&] { return j.motion(corridor, G101, s.tick); };
  auto press = [&](Command k) { step({.action = k}); };
  auto use = [&] { press(Command::Use); };
  auto go = [&](double x, double y) { transitWalk({x, y}); };
  auto way = [&](double x, double y) {
    go((urban().x > network.span ? corridor.end() : corridor.start) + x,
       platformY + y);
  };
  auto wait = [&](auto pred) {
    for (unsigned t = 0; t < 300000; ++t) {
      if (pred())
        return;
      step({});
    }
    throw std::runtime_error("intercity wait failed " + std::to_string(index) +
                             " " + notice);
  };
  auto check = [&](bool ok) {
    if (!ok)
      throw std::runtime_error("intercity input failed " +
                               std::to_string(index) + " " + notice);
  };
  auto saveLoad = [&](std::string name) {
    auto before = s;
    press(Command::Save);
    std::filesystem::copy_file(
        slot_, slot_.string() + name,
        std::filesystem::copy_options::overwrite_existing);
    press(Command::Load);
    check(before == s);
    std::clog << "[Rail resume] " << name << " station=" << motion().station
              << " velocity=" << motion().velocity << " cab=" << j.cab
              << " seat=" << j.seated << '\n';
  };
  auto look = [&](double x, double y, double pitch) {
    V f = j.aboard == None ? cityFrame().axes * V(x, y, 0) : V(x, y, 0);
    step({.turn = std::remainder(atan2(f.y, f.x) - s.yaw, 2 * std::numbers::pi),
          .tilt = pitch - s.pitch});
  };
  auto terminal = [&](bool back) {
    wait([&] {
      auto m = motion();
      return m.returning == back && m.open() &&
             m.remaining > corridor.express.travel + 2400;
    });
  };
  auto end = network.metro.x[2];
  switch (index) {
  case 0: {
    for (unsigned i = 0; i <= 5; i++)
      transitLoop(i);
    double x = network.metro.x[0];
    go(x + 14, -17);
    go(x + 14, 13.55);
    go(x, 13.55);
    go(x, 33.6);
    use();
    go(x, 61.3);
    transitWalk(network.stop(Service::Metro, 0));
    transitWait(Service::Metro, 0);
    use();
    transitWait(Service::Metro, 2);
    use();
    go(end, 61.3);
    go(end, 13.55);
    go(end + 16, 13.55);
    go(end + 17.66, -35);
    way(1.66, 18.95);
    auto before = s.mobility.card;
    use();
    use();
    check(j.ticket &&
          s.mobility.card + network.line(Service::HighSpeed).fareCents ==
              before);
    way(1.66, 6.45);
    way(58.21, 6.45);
    way(58.21, 7.48);
    terminal(false);
    look(-1, -.263, .094);
    break;
  }
  case 1:
    way(58.21, 4.32);
    way(4, 4.32);
    way(4, 2.43);
    use();
    check(j.aboard == G101);
    go(4, 0);
    go(-15, 0);
    go(11.6, 0);
    wait([&] { return motion().station > 10496; });
    saveLoad(".bridge");
    press(Command::Offset);
    break;
  case 2:
    press(Command::Offset);
    wait([&] { return motion().station > 11930; });
    look(1, -.028, -.158);
    break;
  case 3:
    look(.15, 1., -.045);
    press(Command::Seat);
    check(j.seated);
    wait([&] { return motion().station > boreStart + 250; });
    saveLoad(".tunnel");
    press(Command::Seat);
    go(4, 0);
    go(4, 1.14);
    terminal(true);
    use();
    check(j.aboard == None && !j.ticket);
    // At the same door, a used ticket cannot be replayed for the return trip.
    use();
    check(j.aboard == None && notice == "TAP AT G101 GATE");
    way(4, 6.32);
    way(56.25, 6.32);
    way(56.25, 8.1);
    look(-1, -.369, .091);
    break;
  case 4:
    way(4, 7);
    way(1.66, 7);
    way(1.66, 26);
    way(3, 43.92);
    wait([&] { return s.tick % 9720 == 112; });
    use();
    check(j.aboard == Shuttle);
    wait([&] { return s.tick % 9720 == 4978; });
    use();
    check(j.aboard == None);
    wait([&] { return s.tick % 9720 == 5105; });
    use();
    check(j.aboard == Shuttle);
    wait([&] { return s.tick % 9720 == 109; });
    use();
    check(j.aboard == None);
    way(3, 40.48);
    way(19.5, 40.48);
    way(19.5, 54.4);
    look(-1, -.945, .129);
    break;
  case 5: {
    way(16., 40.48);
    way(16., 30);
    way(88, 30);
    way(88, -48);
    way(34., -45.1);
    way(16.34, -45.1);
    auto &d = corridor.goods;
    wait([&] {
      return (j.freight.tick + 86) % (d.dwell + d.travel) == 0 &&
             (j.freight.tick + 86) / (d.dwell + d.travel) % 4 == 3;
    });
    auto id = j.freight.waybill;
    look(-1, .391, .018);
    auto arrival = j.motion(corridor, F2, s.tick);
    check(j.freight.received + 1 == id && j.freight.load > 0 &&
          arrival.velocity > 0 && runLength - arrival.station < 1.);
    std::clog << "[F2] station=" << arrival.station
              << " velocity=" << arrival.velocity << " steel=" << j.freight.load
              << " bill=" << id << '\n';
    break;
  }
  case 6:
    way(34., -45.1);
    way(88, -48);
    check(j.freight.received == j.freight.waybill && j.freight.harborStock > 0);
    way(88, 30);
    way(1.66, 30);
    way(1.66, 19);
    use();
    check(j.ticket);
    way(1.66, 6);
    way(4, 6);
    way(4, 2.46);
    terminal(true);
    use();
    check(j.aboard == G101);
    go(4, 0);
    go(-37, 0);
    press(Command::Career);
    check(j.cab);
    use();
    check(j.duty.authorized);
    wait([&] { return motion().progress() > 6200; });
    press(Command::Fixture);
    wait([&] { return motion().progress() > 8500; });
    saveLoad(".cab");
    wait([&] { return motion().progress() > 10100; });
    press(Command::Part);
    wait([&] { return motion().progress() > 11750; });
    look(-1, 0, -.153);
    break;
  case 7:
    wait([&] { return motion().progress() > 13800; });
    press(Command::Fixture);
    wait([&] { return motion().progress() > 19300; });
    press(Command::Fixture);
    wait([&] { return !motion().returning && motion().open(); });
    use();
    check(!j.cab && jobs.ledger.wallet() == 120000);
    go(-20, 0);
    go(-20, 1.1);
    use();
    check(j.aboard == None);
    returnHome();
    saveLoad(".home");
    press(Command::Receipts);
    check(s.chain.conserved());
    break;
  default:
    throw std::logic_error("unknown rail capture");
  }
  std::clog << "[Intercity] frame=" << index << " tick=" << s.tick
            << " station=" << motion().station
            << " speed=" << motion().velocity * 3.6 << " train=" << j.trainId
            << " cityB=" << harbor.id << " lots=" << harbor.lots.size()
            << " stock=" << j.freight.harborStock
            << " cents=" << jobs.ledger.wallet()
            << " receipts=" << jobs.ledger.entries().size() << '\n';
}
} // namespace omg::industrial
