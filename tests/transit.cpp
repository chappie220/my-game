#include "game/industrial/commute.hpp"
#include <iostream>
#include <set>
#include <unistd.h>
using namespace omg;
using namespace transport;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " at " +                      \
                               std::to_string(__LINE__));                      \
  } while (false)
namespace {
void plan() {
  industrial::Commute city({});
  auto &n = city.network;
  CHECK(n.span >= 9500 && n.blocks.size() > 20000 &&
        n.junctions.size() == 2500);
  std::set<Id> ids;
  std::array<unsigned, 6> zones{};
  for (auto &d : n.districts) {
    CHECK(ids.insert(d.id).second);
    ++zones[unsigned(d.zone)];
  }
  CHECK(zones[0] >= 5 && zones[1] >= 3 && zones[2] >= 2 && zones[3] &&
        zones[4] && zones[5]);
  for (auto &b : n.blocks)
    CHECK(ids.insert(b.id).second && b.height > 0);
  CHECK(n.districts[0].facilities.back() == city.site.plant.id);
  CHECK(n.districts[1].facilities[0] ==
        city.campus.hall(architecture::Program::Machining).building.id);
  CHECK(n.districts[1].facilities[1] ==
        city.campus.hall(architecture::Program::Food).building.id);
  CHECK(city.distribution.gasBus && city.distribution.solarBus &&
        city.field.lab.z(5) < -15);
  CHECK(city.field.routes.size() == 4 && city.field.mine.seam.tonnes);
  CHECK(n.mineX == n.gateway.x - city.field.mine.drift.portal.x);
  for (int i = 0; i < 5; i++) {
    auto &l = n.lines[i];
    CHECK(l.fleet && l.period > 0 && l.edges.size() == l.stops.size() &&
          l.capacity);
  }
  CHECK(n.ring[0].size() > 80 && n.ring[1].size() > 80);
  for (auto &path : n.ring)
    for (auto &p : path)
      CHECK(n.ground(Point(p.p), false, 0.));
  CHECK(n.lines.front().id == city.site.bus.id && n.lines.back().fleet == 0 &&
        !n.intercity_open);
  CHECK(n.lines.back().stops.front().name == "INTERCITY NOT YET OPEN (M6)" &&
        n.lines.back().edges.size() == 1);
  auto field = architecture::Research(city.campus, city.survey, {});
  Network again(city.campus, field, city.site.bus, n.seed);
  CHECK(again.metro.x == n.metro.x &&
        again.blocks.back().center == n.blocks.back().center);
  auto other = architecture::Research(city.campus, city.survey, {});
  Network varied(city.campus, other, city.site.bus, n.seed + 1);
  CHECK(varied.blocks[92].height != n.blocks[92].height);
  std::cout << zones[0] << " residential " << zones[1] << " commercial "
            << zones[2] << " industrial " << n.blocks.size() << " plots\n";
}
void transfers() {
  industrial::Commute c({});
  auto &n = c.network;
  auto &all = c.field.occupancy.entries;
  unsigned stations = 0, tunnels = 0, foundations = 0, caves = 0, labs = 0,
           mines = 0;
  for (auto &a : all) {
    using enum underground::Purpose;
    stations += a.purpose == Station;
    tunnels += a.purpose == Metro;
    foundations += a.purpose == Foundation;
    caves += a.purpose == Cave;
    labs += a.purpose == Laboratory;
    mines += a.purpose == Mine;
    for (auto &b : all)
      if (a.id != b.id)
        CHECK(!underground::conflict(a, b));
  }
  CHECK(stations == 3 && tunnels == 2 && foundations >= 9 && labs >= 5 &&
        mines == 1 && caves == 3);
  for (auto &r : all)
    if (r.purpose == underground::Purpose::Station ||
        r.purpose == underground::Purpose::Metro)
      for (auto &site : n.blocks)
        CHECK(!underground::conflict(n.foundation(site), r));
  for (auto k : {Service::B2, Service::B3, Service::Metro}) {
    auto &l = n.line(k);
    Id epoch = k == Service::Metro ? 0 : 16800;
    auto t = service(l, epoch + 99);
    CHECK(t.boarding() && nextArrival(l, epoch + 99, 0) == 0);
    CHECK(nextArrival(l, epoch + dwellTicks + 60, 0) > 0);
    CHECK(admission(l, t, true) == Boarding::Obstructed);
    t.load = l.capacity;
    CHECK(admission(l, t, false) == Boarding::Full);
    t = service(l, epoch + dwellTicks + 61);
    CHECK(admission(l, t, false) == Boarding::Closed);
    for (unsigned i = 0; i < l.period; i += 61) {
      auto f = n.vehicle(k, service(l, i));
      V p{.165, -.104, .232}, rebased{3821471., 621938., 1720038.};
      CHECK(distance(f.local((f.world(p) + rebased) - rebased), p) < 1e-8);
    }
  }
  // Both cars share the same platform. All four door centres must
  // coincide with the platform openings in both service directions.
  for (unsigned leg = 0; leg < 4; ++leg) {
    auto x = n.line(Service::Metro).stops[leg].platform.x;
    for (auto offset : doorways) {
      int car = offset < 0 ? -1 : 1;
      V local{offset - car * coach, -.86, 0};
      CHECK(interior({Service::Metro, 0, car, local}));
      auto pose = n.vehicle(Service::Metro, Trip{leg, 0, 0., 1., 0, 0}, car);
      CHECK(distance(pose.world(local), V(x + offset, railY - .86, platformZ)) <
            1e-7);
      CHECK(n.ground({x + offset, railY - 2.45}, true, platformZ) == platformZ);
      CHECK(!n.ground({x + offset, railY - 1.5}, true, platformZ));
    }
  }
  CHECK(c.state().bus.eta(c.site.bus, 1) > 0);
  CHECK(!n.metro.ground({n.metro.x[1], 35}, false, -6));
  CHECK(n.metro.ground({n.metro.x[1], 35}, true, -6) == -6);
  double u = std::lerp(n.metro.x[0], n.metro.x[1], .33);
  auto f = n.metro.pose(u);
  CHECK(f.axes[0].y != 0 && f.axes[0].z != 0);
}
void rail() {
  industrial::Commute city({});
  industry::SupplyChain chain;
  auto &f = chain.rail;
  auto &line = city.network.line(Service::Freight);
  auto initial = chain.bin(economy::Good::Ore).available;
  f.advance(chain, line, false);
  CHECK(chain.conserved() && f.load == 16);
  auto snap = chain;
  f.advance(chain, line, true);
  CHECK(chain == snap);
  for (unsigned n = 0; n < line.period && !f.received; n++)
    f.advance(chain, line, false);
  CHECK(f.delivered == 16 &&
        chain.bin(economy::Good::Ore).available == initial + 16 &&
        chain.conserved());
  CHECK(!f.unload(chain, f.manifest) && f.delivered == 16);
  employment::Employment j;
  Duty duty;
  for (auto l : {Service::B2, Service::Metro}) {
    auto begin = j.ledger.wallet();
    duty.begin(j, l, 0);
    auto &route = city.network.line(l);
    Id ticks = l == Service::Metro ? 111 : 16911;
    auto t = service(route, ticks);
    duty.confirm(j, t);
    ticks += dwellTicks + route.edges[0].ticks;
    t = service(route, ticks);
    duty.confirm(j, t);
    duty.confirm(j, t);
    duty.relieve(j);
    auto end = service(route, ticks + route.edges[1].ticks + dwellTicks);
    for (int i = 0; i < 8; i++)
      duty.confirm(j, end);
    CHECK(duty.legs == 1 && j.ledger.wallet() == begin);
    j.task.pauses = 0;
    duty.confirm(j, end);
    CHECK(j.ledger.wallet() == begin);
    duty.confirm(j, t);
    duty.confirm(j, end);
    duty.confirm(j, end);
    CHECK(j.ledger.wallet() == begin + (l == Service::Metro ? 35000 : 20000));
  }
  CHECK(j.careers[1].qualified == 1 && j.careers[7].qualified == 1);
  for (unsigned i = 0; i < 8; i++) {
    auto job = j.careers[i];
    CHECK(job.qualified == unsigned(i == 1 || i == 7));
    for (unsigned k = 0; k < 8; k++) {
      job.qualified = employment::thresholds[k];
      CHECK(job.level() == k + 1);
    }
  }
  namespace fs = std::filesystem;
  auto tmp = fs::temp_directory_path() / ("omg-m5-" + std::to_string(getpid()));
  CHECK(fs::create_directory(tmp));
  industrial::Commute game(tmp / "city");
  for (unsigned i = 0; i < 8; i++)
    game.transitLoop(i);
  auto &s = game.state();
  CHECK(s.line.jobs.ledger.wallet() == 55000 && s.mobility.transfers == 4 &&
        s.chain.rail.delivered > 0);
  game.save();
  industrial::Commute resume(tmp / "city");
  CHECK(resume.state() == s);
  fs::remove_all(tmp);
}
} // namespace
int main(int argc, char **argv) {
  CHECK(argc == 2);
  std::map<std::string_view, void (*)()> tests{
      {"transport.city_network_m5", plan},
      {"transport.metro_and_transfers", transfers},
      {"transport.freight_rail_and_drivers", rail}};
  tests.at(argv[1])();
}
