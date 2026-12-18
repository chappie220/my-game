#include "game/industrial/commute.hpp"
#include <iostream>
#include <set>
#include <unistd.h>
using namespace omg;
using namespace transport;
using enum Train;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " at " +                      \
                               std::to_string(__LINE__));                      \
  } while (false)
namespace {
void route() {
  industrial::Commute game({});
  auto &c = game.corridor;
  auto &city = game.harbor;
  CHECK(game.network.intercity_open && city.id != game.network.seed &&
        city.districts.size() > 9 && city.lots.size() > 700);
  HarborCity same(game.network.seed, c.end()),
      alternate(game.network.seed + 1, c.end());
  CHECK(same.id == city.id && same.lots[0].height == city.lots[0].height &&
        alternate.id != city.id &&
        alternate.lots[0].height != city.lots[0].height);
  std::set<Id> ids;
  for (auto &p : city.lots)
    CHECK(ids.insert(p.id).second &&
          std::abs(p.center.y - platformY) > p.half.y + 55);
  auto &all = game.field.occupancy.entries;
  unsigned count = 0;
  for (auto &r : all)
    if (r.purpose == underground::Purpose::Rail) {
      ++count;
      for (auto &q : all)
        if (r.id != q.id)
          CHECK(!underground::conflict(r, q));
    }
  CHECK(count == 2);
  double maxCurve = 0, grade = 0;
  for (int i = 0; i <= int(runLength); i += 4) {
    auto a = c.section(i);
    CHECK(a.tunnel == (i >= boreStart && i < boreEnd));
    for (int lane = 0; lane < 4; lane++) {
      auto &f = a.paths[lane];
      auto g = c.path(i + 4, lane);
      maxCurve = std::max(maxCurve, distance(g.axes[0], f.axes[0]) / 4);
      grade = std::max(grade, std::abs(f.axes[0].z));
      CHECK(distance(g.origin, f.origin) < 4.3);
      if (lane)
        CHECK(distance(f.origin, a.paths[lane - 1].origin) >= 5.);
      if (f.origin.x < Network::span && i % 64 == 0)
        for (auto &p : game.network.blocks)
          CHECK(std::abs(p.center.x - f.origin.x) > p.half.x + 2.5 ||
                std::abs(p.center.y - f.origin.y) > p.half.y + 2.5);
    }
  }
  CHECK(maxCurve > 0 && maxCurve < 1. / 6000 && grade > 0 && grade < .012 &&
        c.path(12000, 0).origin.z > 28.);
  CHECK(Corridor::signal(600, 685, false) == Aspect::Stop &&
        Corridor::signal(910, 1270, false) == Aspect::Approach &&
        Corridor::signal(0, 2011, false) == Aspect::Clear);
  CHECK(Corridor::signal(0, 1900, true) == Aspect::Stop);
  CHECK(c.cabSignal(c.express.position(100), false) == Aspect::Stop);
  CHECK(c.cabSignal(c.express.position(300), false) == Aspect::Clear);
  industry::SupplyChain chain;
  auto before = chain.bin(economy::Good::Steel).available;
  Cargo freight;
  freight.advance(chain, c.goods, false);
  CHECK(freight.load > 0 && freight.exported == freight.load);
  for (auto *plan : {&c.local, &c.goods}) {
    CHECK(plan->dwell >= 144 && plan->travel < plan->cycle() / 2);
    double v = 0;
    for (unsigned t = 1; t <= plan->cycle(); ++t) {
      auto a = plan->position(t - 1), b = plan->position(t);
      CHECK(std::abs(b.station - a.station) <= 40. / 60. + 1e-8);
      v = std::max(v, std::abs(b.velocity));
    }
    CHECK(std::abs(v * 3.6 - (plan == &c.local ? 144 : 100)) < 1e-7);
  }
  auto snap = freight;
  freight.advance(chain, c.goods, true);
  CHECK(snap == freight);
  for (unsigned i = 0; i < c.goods.cycle() / 2; ++i) {
    auto m = c.goods.position(freight.tick);
    if (m.velocity > 0)
      CHECK(freight.load == snap.load && freight.harborStock == 0);
    freight.advance(chain, c.goods, false);
  }
  CHECK(freight.harborStock > 0 && !freight.deliver(freight.waybill) &&
        chain.conserved());
  CHECK(freight.harborStock + chain.bin(economy::Good::Steel).available ==
        before);
  std::cout << "Harbor lots " << city.lots.size() << " minimum radius "
            << 1. / maxCurve << " grade " << grade << " steel "
            << freight.harborStock << '\n';
}
void journey() {
  namespace fs = std::filesystem;
  auto dir =
      fs::temp_directory_path() / ("omg-hsr-" + std::to_string(getpid()));
  CHECK(fs::create_directory(dir));
  industrial::Commute game(dir / "world");
  auto &c = game.corridor;
  using world::RailStream;
  using world::Travel;
  CHECK(RailStream::horizon(Travel::Foot, 1) <
            RailStream::horizon(Travel::Bus, 12) &&
        RailStream::horizon(Travel::Bus, 12) <
            RailStream::horizon(Travel::Express, 83));
  RailStream stream;
  CHECK(!stream.prepare(c, Travel::Express, 11351, -83, -1, 0));
  Run train;
  employment::Employment jobs;
  train.step(jobs, c.express, false, false);
  CHECK(train.tick == 0);
  CHECK(stream.prepare(c, Travel::Express, 11351, -83, -1, 32));
  CHECK(stream.pages.contains(RailStream::page(11351) - 16) &&
        !stream.pages.contains(RailStream::page(11351) + 16));
  double top = 0;
  for (unsigned t = 0; t < c.express.cycle(); t += 11) {
    auto s = c.express.position(t);
    auto pose = c.car(G101, s, 12);
    CHECK(stream.prepare(c, Travel::Express, s.station, s.velocity,
                         s.returning ? -1 : 1, 4));
    CHECK(stream.supported(c, G101, s));
    if (t % 121 == 0) {
      Journey boarding;
      boarding.aboard = G101;
      boarding.duty.tick = t;
      auto cross = [&](double x) {
        boarding.local.x = x;
        return boarding.frame(c, 0).world({x - Journey::coachAt(x), 0., 1.62});
      };
      for (double joint : {-24., 0., 24.})
        CHECK(distance(cross(joint - .0001), cross(joint + .0001)) < .0003);
    }
    V p{-.114, .2, .4}, shift{3790921., -2291825., 5349706.};
    CHECK(distance(pose.local((pose.world(p) + shift) - shift), p) < 1e-8);
    CHECK(std::abs(s.velocity) * 3.6 <= Corridor::limit(s.station) + .001);
    top = std::max(top, std::abs(s.velocity) * 3.6);
  }
  CHECK(std::abs(top - 300) < .001);
  for (unsigned k = 0; k < 8; ++k) {
    game.railLoop(k);
    if (k != 5)
      continue;
    // Branch off from the freight observation deck on foot. The main
    // journey continues on the HSR diagram after this K201 check.
    game.save();
    industrial::Commute local(dir / "world");
    auto &s = local.state();
    auto at = [&](double x, double y) {
      local.transitWalk({c.end() + x, platformY + y});
    };
    at(34, -45.1);
    at(88, -45.1);
    at(88, -27.42);
    at(4, -27.42);
    auto waitForStop = [&](bool inbound) {
      for (unsigned t = 0; t < c.local.cycle(); ++t) {
        auto m = s.journey.motion(c, K201, s.tick);
        if (m.returning == inbound && m.open())
          return;
        local.step({});
      }
      throw std::runtime_error("missed K201");
    };
    waitForStop(true);
    auto fare = s.mobility.card;
    local.step({.action = industrial::Command::Use});
    CHECK(s.journey.aboard == K201 && s.mobility.card + 1000 == fare);
    local.transitWalk({4, 0});
    local.transitWalk({12, 0});
    for (unsigned i = 0; i < c.local.travel / 2; ++i)
      local.step({});
    CHECK(s.journey.motion(c, K201, s.tick).velocity < 0);
    local.transitWalk({4, 0});
    local.transitWalk({4, 1.14});
    waitForStop(false);
    local.step({.action = industrial::Command::Use});
    CHECK(s.journey.aboard == None &&
          distance(local.urban(), Point(c.start + 4, platformY - 27.42)) < .01);
  }
  for (auto p : {"world.bridge", "world.tunnel", "world.cab", "world.home"}) {
    industrial::Commute restart(dir / p);
    auto saved = restart.state();
    auto &j = saved.journey;
    if (j.train()) {
      CHECK(j.trainId == c.vehicle(G101));
      auto t = j.motion(c, G101, saved.tick);
      CHECK(t.velocity != 0 && restart.railReady(G101, 32));
      if (j.seated)
        CHECK(c.tunnel(t.station));
      if (j.cab)
        CHECK(j.duty.authorized && t.returning);
    }
    restart.save();
    industrial::Commute next(dir / p);
    CHECK(next.state() == saved);
    restart.step({});
    next.step({});
    CHECK(restart.state() == next.state());
  }
  CHECK(game.state().line.jobs.ledger.wallet() == 120000);
  fs::remove_all(dir);
}
void driver() {
  using namespace employment;
  Employment jobs;
  Diagram timetable(G101);
  for (int i = 0; i < 80000; i++)
    CHECK(jobs.ledger.wallet() == 0);
  Run run;
  run.tick = 108;
  auto m = [&] { return run.motion(timetable); };
  run.claim(jobs, m());
  run.dispatch(m(), false);
  for (int i = 0; i < 7000; ++i)
    run.step(jobs, timetable, false, true);
  while (m().progress() < 4500)
    run.step(jobs, timetable, false, true);
  run.brake(m());
  for (int i = 0; i < 1080; ++i)
    run.step(jobs, timetable, false, true);
  CHECK(std::abs(m().velocity * 3.6 - 240) < 1e-5 &&
        Corridor::limit(m().station) == 300);
  auto freeze = run;
  run.step(jobs, timetable, true, true);
  CHECK(run == freeze);
  run.relieve(jobs);
  for (unsigned i = 0; i < timetable.cycle(); i++)
    run.step(jobs, timetable, false, true);
  CHECK(!run.handoff(jobs, m()) && jobs.ledger.wallet() == 0);
  auto berth = [&] {
    for (unsigned i = 0; i < timetable.cycle() && !m().open(); i++)
      run.step(jobs, timetable, false, true);
    CHECK(m().open());
  };
  berth();
  run.resume(jobs, m());
  run.dispatch(m(), true);
  CHECK(run.violation && !run.authorized);
  run.dispatch(m(), false);
  for (unsigned i = 0; i < timetable.cycle(); ++i)
    run.step(jobs, timetable, false, true);
  CHECK(!run.handoff(jobs, m()) && jobs.task.stage == Stage::Rework &&
        jobs.ledger.entries().empty());
  auto id = jobs.task.instance;
  auto complete = [&](bool manual) {
    run.dispatch(m(), false);
    for (unsigned i = 0; i < timetable.cycle(); i++) {
      auto t = m();
      if (t.returning != run.returning && t.open())
        break;
      if (t.progress() > 5800 && !run.limited)
        run.brake(t);
      if (t.progress() > 19300 && !run.automaticStop)
        run.brake(t);
      if (manual && t.progress() > runLength - .8) {
        run.brake(t);
        break;
      }
      run.step(jobs, timetable, false, true);
    }
    return run.handoff(jobs, m());
  };
  run.resume(jobs, m());
  CHECK(complete(false) == 10000 && jobs.task.instance == id);
  for (int i = 0; i < 10; i++)
    CHECK(!run.handoff(jobs, m()));
  CHECK(jobs.careers[8].qualified == 1 && jobs.ledger.wallet() == 120000 &&
        jobs.ledger.entries().size() == 1);
  run.claim(jobs, m());
  unsigned quality = complete(true);
  CHECK(quality > 9500 && quality < 10000);
  CHECK(jobs.ledger.wallet() ==
        120000 + economy::piecework(jobs.task.quote, quality));
  for (unsigned i = 0; i < 8; ++i) {
    CHECK(!jobs.careers[i].qualified);
    Career a{};
    a.qualified = thresholds[i];
    CHECK(a.level() == i + 1);
  }
}
} // namespace
int main(int argc, char **argv) {
  CHECK(argc == 2);
  std::map<std::string_view, void (*)()> cases{
      {"transport.intercity_hsr_corridor", route},
      {"transport.hsr_riding_prefetch_save", journey},
      {"employment.hsr_driver_piecework", driver}};
  cases.at(argv[1])();
}
