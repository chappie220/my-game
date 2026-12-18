#include "game/industrial/commute.hpp"
#include <format>
#include <iostream>
#include <numbers>
namespace omg::industrial {
using transport::Service;
using enum Service;
void Commute::transitWalk(Point target) {
  auto &s = state();
  for (int i = 0; i < 22000; i++) {
    auto delta = s.voyage.aboard() ? target - Point(s.voyage.local)
                 : s.journey.aboard != transport::Train::None
                     ? target - Point(s.journey.local)
                 : s.mobility.ride.aboard()
                     ? target - Point(s.mobility.ride.local)
                     : Point(cityFrame().axes * V(target - urban(), 0));
    if (length(delta) < .006)
      return;
    step({std::min(1., length(delta) / .047), 0,
          std::remainder(atan2(delta.y, delta.x) - s.yaw, 2 * std::numbers::pi),
          0});
  }
  auto p = urban();
  throw std::runtime_error(
      std::format("transit walk blocked {},{},{} to {},{} {}", p.x, p.y,
                  depth(), target.x, target.y, notice));
}
void Commute::transitWait(Service l, unsigned leg) {
  auto &a = state().mobility.ride;
  auto &line = network.line(l);
  for (unsigned n = 0; n < line.period + 720; n++) {
    for (unsigned i = 0; i < line.fleet; i++) {
      if (a.aboard() && i != a.vehicle)
        continue;
      auto t = trip(l, i);
      if (t.leg == leg && t.boarding() && t.until > line.edges[leg].ticks + 192)
        return;
    }
    step({});
  }
  throw std::runtime_error("service did not arrive");
}
void Commute::transitLoop(unsigned index) {
  auto &s = state();
  auto &m = s.mobility;
  auto press = [&](Command cmd) { step({.action = cmd}); };
  auto use = [&] { press(Command::Use); };
  auto saveLoad = [&] {
    auto prior = s;
    press(Command::Save);
    press(Command::Load);
    if (prior != s)
      throw std::runtime_error("transit resume changed state");
  };
  auto look = [&](double x, double y, double pitch) {
    V f = m.ride.aboard() ? V(x, y, 0) : cityFrame().axes * V(x, y, 0);
    step({.turn = std::remainder(atan2(f.y, f.x) - s.yaw, 2 * std::numbers::pi),
          .tilt = pitch - s.pitch});
  };
  auto go = [&](double x, double y) { transitWalk({x, y}); };
  auto campusWalk = [&](double x, double y) {
    transitWalk(network.gateway - Point(x, y));
  };
  auto ride = [&](Service l, unsigned k) {
    transitWalk(network.stop(l, k));
    transitWait(l, k);
    use();
    if (m.ride.line != l)
      throw std::runtime_error("boarding failed " + notice);
  };
  auto [works, hub, end] = network.metro.x;
  auto down = [&](double x) {
    go(x, 13.55);
    go(x, 33.6);
    use();
    go(x, 61.3);
  };
  auto up = [&](double x) {
    go(x, 61.3);
    go(x, 13.55);
  };
  auto &j = s.line.jobs;
  auto drive = [&](Service l, unsigned start) {
    ride(l, start);
    press(Command::Career);
    use();
    if (!m.duty.dispatched)
      throw std::runtime_error("dispatch failed " + notice);
    transitWait(l, start + 1);
    use();
    use();
    saveLoad();
    transitWait(l, (start + 2) % 4);
    use();
    if (j.task.stage != employment::Stage::Settled)
      throw std::runtime_error("handoff failed " + notice);
    use();
  };
  auto &rail = s.chain.rail;
  switch (index) {
  case 0:
    for (unsigned k = 0; k <= 3; k++)
      replay(k);
    campusWalk(0, -2.33);
    campusWalk(13.6, -2.33);
    campusWalk(13.6, 26);
    go(14, 0);
    break;
  case 1: {
    auto b = network.stop(B2, 0);
    go(b.x + 5.97, 0);
    go(b.x + 5.97, -14);
    go(b.x + 3.394, -14.69);
    while (s.tick < 16894)
      step({});
    look(-1, 1.026, .039);
    break;
  }
  case 2: {
    auto b = network.stop(B2, 0);
    go(b.x, -10.59);
    ride(B2, 0);
    transitWait(B2, 1);
    use();
    go(hub + 11, -8.08);
    go(hub + 11, 13.5);
    go(hub, 13.55);
    go(hub, 27.44);
    look(.002, 1, -.042);
    break;
  }
  case 3:
    go(hub, 33.6);
    use();
    go(hub, 61.3);
    go(hub + 22.69, 60.25);
    transitWait(Metro, 3);
    look(-1, .731, .027);
    break;
  case 4: {
    go(hub + transport::metroDoor, 61.3);
    ride(Metro, 3);
    go(-4, 0);
    // Walk through the articulated connection and back before the tunnel save.
    go(-transport::coach + .012, 0);
    step({.forward = 1.});
    if (m.ride.car != -1)
      throw std::runtime_error("west gangway blocked");
    step({.forward = -1.});
    if (m.ride.car != 1)
      throw std::runtime_error("east gangway blocked");
    go(5.561, 0);
    for (unsigned i = 0;
         i < network.line(Metro).period && trip(Metro).fraction < .37; i++)
      step({});
    if (trip(Metro).fraction < .37)
      throw std::runtime_error("metro stalled");
    look(-1, .036, -.098);
    saveLoad();
    break;
  }
  case 5: {
    go(-4, 0);
    go(-4, -.86);
    transitWait(Metro, 0);
    use();
    up(works);
    go(works + 14, 13.55);
    go(works + 14, -17);
    go(network.warehouseX + 14.5, -22.1);
    auto &line = network.line(Freight);
    for (unsigned n = 0; n < line.period * 5; n++) {
      auto t = transport::service(line, rail.tick);
      if (!t.leg && t.fraction > .995 && rail.load)
        break;
      step({});
    }
    if (!rail.load)
      throw std::runtime_error("no inbound consist");
    look(-1, -.665, .097);
    break;
  }
  case 6: {
    auto waybill = rail.manifest;
    go(works + 14, -17);
    go(works + 14, 13.55);
    if (rail.received < waybill)
      throw std::runtime_error("missing rail receipt");
    down(works);
    drive(Metro, 0);
    up(end);
    go(end + 16, 13.55);
    go(end + 17.66, -35);
    go(end + 17.66, -61.05);
    use();
    go(end + 17.66, -69);
    go(end + 19.45, -73.65);
    look(-1, -.045, .20);
    break;
  }
  case 7:
    go(end + 17.66, -69);
    go(end + 17.66, -35);
    go(end + 16, 12.9);
    drive(B3, 2);
    go(works - 14, -12.5);
    go(works - 14, 0);
    go(47, 0);
    go(5, 0);
    campusWalk(13.6, 26);
    campusWalk(13.6, -2.33);
    campusWalk(0, -2.33);
    replay(7);
    saveLoad();
    press(Command::Receipts);
    if (j.ledger.wallet() != 55000 || j.ledger.entries().size() != 2 ||
        !s.chain.conserved())
      throw std::runtime_error("unbalanced driver receipts");
    break;
  default:
    throw std::logic_error("invalid transit frame");
  }
  std::clog << "[Transit] frame=" << index << " tick=" << s.tick
            << " line=" << unsigned(m.ride.line) << " rail=" << rail.received
            << " tonnes=" << rail.delivered << " cents=" << j.ledger.wallet()
            << " receipts=" << j.ledger.entries().size() << std::endl;
}
} // namespace omg::industrial
