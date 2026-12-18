#include "game/industrial/commute.hpp"
#include <cmath>
#include <format>
#include <iostream>
#include <numbers>
namespace omg::industrial {
void Commute::replay(unsigned frame) {
  using enum Command;
  using employment::Stage;
  const auto &s = state();
  const auto &task = s.line.jobs.task;
  auto press = [&](Command cmd) { step({.action = cmd}); };
  auto until = [&](auto predicate, unsigned limit, const char *event) {
    for (unsigned i = 0; i < limit && !predicate(); ++i)
      step({});
    if (!predicate())
      throw std::runtime_error(
          std::format("commute stalled at {} frame={} stage={} pause={} bus={} "
                      "speed={} notice={}",
                      event, frame, unsigned(task.stage), task.pauses,
                      s.bus.leg, s.bus.speed, notice));
  };
  auto aim = [&](Point dir, double pitch) {
    double yaw = std::atan2(dir.y, dir.x);
    step({.turn = std::remainder(yaw - s.yaw, 2 * std::numbers::pi),
          .tilt = pitch - s.pitch});
  };
  auto go = [&](Point dest) {
    for (int i = 0; i < 2000; ++i) {
      Point pos = s.rider ? Point(s.rider->local) : Point(s.feet);
      Point d = dest - pos;
      if (glm::length(d) < .01)
        return;
      step({std::min(1., glm::length(d) / .047), 0,
            std::remainder(std::atan2(d.y, d.x) - s.yaw, 2 * std::numbers::pi),
            0});
    }
    throw std::runtime_error(
        std::format("commute path blocked frame={} feet={}/{} goal={}/{}",
                    frame, s.feet.x, s.feet.y, dest.x, dest.y));
  };
  auto walk = [&](unsigned k, double y) {
    go(Point(site.rooms[k].world({0, y})));
  };
  auto door = [&](unsigned k) {
    walk(k, -.88);
    if (!s.open[k])
      press(Use);
  };
  auto wait = [&](unsigned k) {
    until(
        [&] {
          return s.bus.motion == transport::Motion::Dwell && s.bus.leg == k &&
                 s.bus.ticks < 720;
        },
        36000, "boarding");
  };
  auto checkpoint = [&] {
    auto before = s;
    press(Save);
    press(Load);
    if (notice != "SLOT RESTORED" || !(s == before))
      throw std::runtime_error("commute checkpoint mismatch");
  };
  auto boardAt = [&](unsigned k) {
    go(site.bus.stops[k].platform);
    wait(k);
    press(Use);
    until([&] { return s.rider && !s.crossing; }, 50, "boarding step");
    go({-.24, 0});
    press(Seat);
    until([&] { return s.bus.speed > 4; }, 1500, "departure");
    if (!s.rider->seated || s.rider->sitting != transport::sitDuration ||
        glm::distance(s.rider->local, s.rider->seat()) > 1e-8)
      throw std::runtime_error("seat not occupied");
    press(Use);
    if (s.crossing || notice != "WAIT AT OPEN DOOR")
      throw std::runtime_error("moving alight permitted");
    checkpoint();
  };
  auto arrive = [&](unsigned k) {
    if (s.rider->seated)
      press(Seat);
    until([&] { return !s.rider->sitting; }, transport::sitDuration,
          "stand up");
    go({transport::doorX, 0});
    wait(k);
    press(Use);
    until([&] { return !s.rider; }, 45, "alighting step");
    aim(Point(site.rooms[k].frame.axes[1]), .17);
  };
  switch (frame) {
  case 0:
    if (world_.expedition.revision)
      throw std::invalid_argument("commute replay requires fresh slot");
    break;
  case 1: {
    walk(0, .95);
    press(Use);
    auto &r = site.rooms[0];
    walk(0, -r.approach);
    go(Point(r.world({-std::min(3.36, r.width * .48), 2.78 - r.approach})));
    wait(0);
    notice = "B1 / BOARDING";
    aim(Point(vehicle().origin - s.feet + 1.23 * site.rooms[0].frame.axes[1]),
        .009);
    break;
  }
  case 2:
    boardAt(0);
    press(Seat);
    until([&] { return !s.rider->sitting; }, transport::sitDuration, "aisle");
    go({-2.96, 0});
    aim({1, -.045}, -.135);
    break;
  case 3:
    arrive(1);
    aim(Point(site.rooms[1].frame.axes[1] + .084 * site.rooms[1].frame.axes[0]),
        .182);
    break;
  case 4:
    door(1);
    walk(1, .64);
    aim(Point(site.rooms[1].frame.axes[1] + .035 * site.rooms[1].frame.axes[0]),
        .126);
    break;
  case 5: {
    walk(1, 2.91);
    press(Use);
    press(Part);
    press(Use);
    checkpoint();
    press(Fixture);
    press(Offset);
    press(Use);
    press(Use);
    until([&] { return s.line.robot.tick == 314; }, 400, "pickup");
    press(Pause);
    checkpoint();
    press(Power);
    press(Fault);
    press(Pause);
    press(Power);
    if (s.line.robot.tick != 314 || !s.line.service.fault)
      throw std::runtime_error("multi-reason pause lost");
    press(Fault);
    press(Water);
    press(Sewer);
    press(Freight);
    press(Water);
    press(Sewer);
    if (s.line.robot.tick != 315 ||
        task.pauses != employment::bit(employment::PauseReason::Freight))
      throw std::runtime_error("utility outage advanced production");
    press(Freight);
    until([&] { return s.line.robot.tick == 328; }, 90, "recovery");
    walk(1, 3.61);
    go(Point(site.rooms[1].world({-.422, 4.11})));
    aim(Point(site.rooms[1].frame.axes[1] - .125 * site.rooms[1].frame.axes[0]),
        .015);
    break;
  }
  case 6: {
    auto inspect = [&] {
      until([&] { return task.stage == Stage::AwaitingInspection; }, 1200,
            "inspection");
    };
    // Enter the guard opening on foot, verify the safety stop, then withdraw.
    auto gate = [&](double y) { go(Point(site.rooms[1].world({-.4, y}))); };
    gate(4.35);
    gate(5.03);
    auto stopped = s.line.robot.tick;
    step({});
    if (!s.line.service.intrusion || s.line.robot.tick != stopped)
      throw std::runtime_error("guard interlock failed");
    gate(4.35);
    walk(1, 3.61);
    inspect();
    press(Use);
    if (task.stage != Stage::Rework || s.line.jobs.ledger.wallet())
      throw std::runtime_error("reject paid");
    checkpoint();
    press(Offset);
    press(Use);
    press(Use);
    inspect();
    checkpoint();
    press(Use);
    checkpoint();
    if (task.stage != Stage::Settled || s.line.jobs.ledger.wallet() != 15000 ||
        s.line.jobs.careers[0].qualified != 1 || !s.line.stock.conserved())
      throw std::runtime_error("incorrect settlement");
    walk(1, 2.96);
    aim(Point(site.rooms[1].frame.axes[1] + .32 * site.rooms[1].frame.axes[0]),
        -.13);
    notice = "REWORK PASSED";
    break;
  }
  case 7: {
    walk(1, -site.rooms[1].approach);
    boardAt(1);
    arrive(0);
    door(0);
    walk(0, 2.35);
    aim(-Point(site.rooms[0].frame.axes[1]), -.04);
    if (s.rider || nearest() != 0 || task.stage != Stage::Settled ||
        !s.line.stock.conserved())
      throw std::runtime_error("return incomplete");
    notice = "HOME / ROUND TRIP COMPLETE";
    break;
  }
  default:
    throw std::logic_error("extra commute frame");
  }
  std::clog << std::format(
      "[Commute] frame={} tick={} ride={} station={} phase={} arm={} rework={} "
      "qualified={} cents={} receipts={} revision={}\n",
      frame, s.tick, bool(s.rider), s.bus.leg, unsigned(task.stage),
      s.line.robot.tick, task.retries, s.line.jobs.careers[0].qualified,
      s.line.jobs.ledger.wallet(), s.line.jobs.ledger.entries().size(),
      world_.expedition.revision);
}
} // namespace omg::industrial
