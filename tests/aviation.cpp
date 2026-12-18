#include "game/industrial/commute.hpp"
#include <iostream>
#include <unistd.h>
namespace {
using namespace omg;
using namespace transport;
using namespace employment;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " at " +                      \
                               std::to_string(__LINE__));                      \
  } while (false)
void flight() {
  namespace fs = std::filesystem;
  auto dir =
      fs::temp_directory_path() / ("omg-overseas-" + std::to_string(getpid()));
  CHECK(fs::create_directory(dir));
  industrial::Commute game(dir / "world");
  auto &a = game.air;
  CHECK(Airport::plan(1, 8000, 25000).size == AirportClass::Local);
  CHECK(a.harbor.size == AirportClass::Regional &&
        a.alpine.size == AirportClass::Hub && a.harbor.runway >= 2800 &&
        a.alpine.id != a.harbor.id);
  CHECK(a.ocean > 500000 && a.length > 2e6 && a.skyline.size() > 200);
  CHECK(planet::sample(a.world, a.up(a.length)).height > 0);
  CHECK(planet::sample(a.world, a.up(a.length - a.ocean * .47)).water > .6);
  CHECK(std::abs(planet::arcDistance(a.source, a.up(a.length), a.world.radius) -
                 a.length) < .001);
  CHECK(a.harbor.floor({0, -61}, false, true) &&
        !a.harbor.floor({12, -19}, false, true));
  CHECK(!a.harbor.floor({12, -5}, true, false));
  for (double y = -46; y < -2.01; y += .1)
    CHECK(a.harbor.floor({12, y}, true, true) == AirRoute::floorZ);
  CHECK(a.lod(10800) < a.lod(2000) && a.lod(2000) < a.lod(0));
  for (bool back : {false, true}) {
    auto prev = a.pose(0, back);
    unsigned phases = 0;
    for (Id tick = 0; tick <= a.duration; tick += 7) {
      auto m = a.pose(tick, back);
      CHECK(distance(prev.body.origin, m.body.origin) < 28.);
      CHECK(m.altitude >= 0 && m.altitude <= 10800.01 && m.gear >= 0 &&
            m.gear <= 1);
      if (m.phase == FlightPhase::Cruise)
        CHECK(!m.gear && m.speed == 230);
      if (m.phase == FlightPhase::Touchdown)
        CHECK(m.gear == 1);
      phases |= 1u << unsigned(m.phase);
      prev = m;
    }
    auto end = a.pose(a.duration, back);
    phases |= 1u << unsigned(end.phase);
    CHECK(phases == 2047 &&
          distance(end.body.origin,
                   a.field(!back).world({0, 0, AirRoute::floorZ})) < 1e-5);
    auto approach = a.pose(a.landing - 1200, back);
    SkyStream cache;
    CHECK(!cache.prepare(a, approach, back, 0));
    CHECK(cache.prepare(a, approach, back, 12));
    CHECK(cache.pages.contains(int(ceil(a.length / SkyStream::pitch))));
  }
  for (unsigned i = 0; i < 8; i++)
    game.voyageLoop(i);
  for (auto name :
       {".climb", ".cruise", ".approach", ".pilot", ".ferry", ".paid"}) {
    auto p = dir / (std::string("world") + name);
    industrial::Commute first(p);
    auto v = first.state().voyage;
    auto &jobs = first.state().line.jobs;
    if (v.mode == Carrier::Aircraft) {
      CHECK(!jobs.careers[9].qualified && !jobs.ledger.wallet());
      CHECK(v.vehicle == a.aircraft);
      auto original = first.state().tick;
      first.step({.action = industrial::Command::Power});
      auto end = first.state().tick;
      industrial::Commute slow(p);
      for (auto t = original; t < end; ++t)
        slow.step({});
      CHECK(first.state() == slow.state());
      if (v.cockpit) {
        // Fork from a real mid-flight checkpoint. The relieved crew may
        // complete the flight but can never claim the interrupted run.
        using enum industrial::Command;
        slow.step({.action = Pause});
        slow.step({.action = Save});
        industrial::Commute relief(p);
        CHECK(relief.state() == slow.state());
        auto &trip = relief.state().voyage.flight;
        auto &crew = relief.state().line.jobs;
        CHECK(crew.task.pauses && !trip.pilot.relief);
        relief.step({.action = Part});
        CHECK(trip.pilot.relief);
        relief.step({.action = Power});
        for (int n = 0; n < 80000 && trip.running; n++)
          relief.step({});
        CHECK(trip.tick == a.duration);
        relief.step({.action = Use});
        CHECK(!crew.careers[9].qualified && crew.ledger.entries().empty());
        relief.step({.action = Pause});
        CHECK(!trip.tick && !trip.pilot.relief && !crew.task.pauses &&
              crew.task.instance == jobs.task.instance);
      }
    } else if (v.mode == Carrier::Ferry)
      CHECK(v.ship.tons > 0);
    else
      CHECK(jobs.ledger.wallet() == 600000 && jobs.careers[9].qualified == 1 &&
            jobs.careers[9].xp == 10);
  }
  fs::remove_all(dir);
}
void sea() {
  industrial::Commute g({});
  auto &c = g.air;
  CHECK(Seaway::pier({788, 72}) && Seaway::pier({1748, 72}) &&
        !Seaway::pier({999, 72}));
  CHECK(Seaway::spur(72) == -40 && Seaway::spur(595) == -65);
  CHECK(g.harborFloor({g.corridor.end() + 738, platformY + 72}, {}));
  double roll = 0;
  for (Id i = 0; i < 2 * Seaway::leg; i += 7) {
    auto boat = Seaway::ferry(i);
    V player{1.31, .244, 1.6};
    CHECK(distance(boat.local(boat.world(player)), player) < 1e-9);
    roll = std::max(roll, std::abs(boat.axes[1].z));
    CHECK(std::abs(boat.axes[2].z) > .985 && std::abs(boat.origin.z) < .3);
    if (Seaway::open(i)) {
      bool back = i >= Seaway::leg;
      CHECK(distance(boat.world({back ? 17.6 : -17.6, 0, 0}),
                     V(back ? 1748. : 788., 72., 0)) < 1.6);
    }
  }
  CHECK(roll > .001);
  Cargo rail;
  industry::SupplyChain stock;
  for (unsigned i = 0; i <= g.corridor.goods.cycle() / 2; i++)
    rail.advance(stock, g.corridor.goods, false);
  auto start = rail.harborStock;
  Shipping ship;
  CHECK(start && ship.load(rail) && !ship.load(rail));
  auto span = Shipping::span(c);
  CHECK(!ship.unload(c, ship.bill) && ship.tons == start);
  CHECK(ship.pose(c, 0).origin.x == 795.);
  Voyage passenger;
  passenger.mode = Carrier::Ferry;
  CHECK(!passenger.clear({17., 4.}));
  ship.advance(c, span, true);
  CHECK(ship.elapsed == 0);
  ship.advance(c, span / 2, false);
  CHECK(ship.distance(c) > c.length * .4 && ship.distance(c) < c.length * .6);
  CHECK(rail.harborStock + ship.tons == start);
  ship.advance(c, span - span / 2, false);
  CHECK(!ship.unload(c, ship.bill) && ship.delivered == start && !ship.tons);
  CHECK(std::abs(ship.pose(c, 0).origin.x - c.length + 2038.) < .01);
  ship.advance(c, span, false);
  CHECK(!ship.elapsed && stock.conserved());
  std::cout << "island route roll " << roll << " exported " << ship.delivered
            << " bill " << ship.bill << '\n';
}
void pilot() {
  industrial::Commute g({});
  auto &a = g.air;
  CHECK(AirRoute::fare(1300000, 100) == 300000 &&
        AirRoute::fare(8800000, 255) == 1500000 &&
        AirRoute::fare(a.length, 144) == 600000);
  Employment jobs;
  Pilot p;
  p.claim(jobs, a, 1);
  auto id = jobs.task.instance;
  p.handOver(jobs);
  CHECK(!p.settle(jobs, 1) && !jobs.ledger.wallet());
  p.claim(jobs, a, 2);
  CHECK(!p.settle(jobs, 2) && jobs.task.stage == Stage::Rework &&
        !jobs.ledger.wallet());
  p.claim(jobs, a, 3);
  CHECK(jobs.task.instance == id);
  for (auto t : {a.lineup + 2006, a.liftoff + a.climb + 1})
    p.confirm(a.pose(t, false));
  auto confirmAt = [&](double h) {
    for (Id t = a.landing - 9900; t < a.landing; t++) {
      auto m = a.pose(t, false);
      if (m.altitude <= h) {
        p.confirm(m);
        return;
      }
    }
  };
  confirmAt(300);
  confirmAt(12);
  CHECK(p.settle(jobs, 3) == 10000 && jobs.ledger.wallet() == 600000);
  for (int i = 0; i < 14; i++)
    CHECK(!p.settle(jobs, 3));
  CHECK(jobs.ledger.entries().size() == 1);
  for (int i = 0; i < 8; i++) {
    CHECK(!jobs.careers[i].qualified);
    Career c;
    c.qualified = thresholds[i];
    CHECK(c.level() == unsigned(i + 1));
  }
  CHECK(jobs.careers[9].qualified == 1 && !jobs.careers[8].qualified);
  p.claim(jobs, a, 4);
  auto rotate = a.pose(a.lineup + 2006, false);
  p.confirm(rotate);
  p.confirm(a.pose(a.liftoff + a.climb + 1, false));
  confirmAt(300);
  confirmAt(6);
  auto score = p.settle(jobs, 4);
  CHECK(score == 9880 && jobs.ledger.wallet() == 1192800);
  CHECK(jobs.careers[9].qualified == 2 && jobs.ledger.entries().size() == 2);
  p.claim(jobs, a, 5);
  p.confirm(rotate);
  p.handOver(jobs);
  CHECK(!p.settle(jobs, 5) && jobs.ledger.wallet() == 1192800);
}
} // namespace
int main(int argc, char **argv) {
  CHECK(argc == 2);
  std::map<std::string_view, void (*)()> suite{
      {"transport.aviation_and_flight", flight},
      {"transport.maritime_port_ferry", sea},
      {"employment.pilot_piecework", pilot}};
  suite.at(argv[1])();
}
