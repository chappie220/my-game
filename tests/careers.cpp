#include "game/industrial/commute.hpp"
#include <iostream>
#include <numeric>
#include <set>
#include <unistd.h>

namespace {
using namespace omg;
using namespace employment;
using enum Occupation;
using economy::Cents;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " at " +                      \
                               std::to_string(__LINE__));                      \
  } while (false)
constexpr std::array<Cents, 15> base{15000, 20000, 10000, 12000,  80000,
                                     25000, 30000, 35000, 120000, 600000,
                                     50000, 5000,  30000, 18000,  2000};

void factory(industry::Line &line, const city::Plant &plant, unsigned quality,
             unsigned wait) {
  using enum industry::Action;
  using enum industry::Result;
  auto action = [&](industry::Action cmd) {
    CHECK(line.act(cmd, plant) == Changed);
  };
  for (auto cmd : {Claim, SelectPart, Reserve, SelectFixture, Clamp, Run})
    action(cmd);
  if (wait) {
    action(Pause);
    auto paused = line;
    for (unsigned i = 0; i < wait; ++i)
      line.step();
    CHECK(line == paused);
    action(Pause);
  }
  if (line.jobs.occupation == AutomotiveAssembler)
    for (int i = 0; i < 4; ++i)
      action(Tighten);
  else
    for (unsigned i = 0; i < industry::Robot::duration; ++i)
      line.step();
  CHECK(line.act(Submit, plant, quality) == Paid);
  for (unsigned i = 0; i < 10; ++i)
    CHECK(line.act(Submit, plant) == Duplicate);
  action(Ship);
  action(Deliver);
  CHECK(line.stock.conserved());
}
void robotPay(industrial::Commute &game) {
  auto quick = game.state().line;
  auto delayed = quick;
  factory(quick, game.site.plant, 10000, 0);
  factory(delayed, game.site.plant, 10000, 48000);
  CHECK(delayed == quick && robotOperator.parts == 100);
  CHECK(quick.jobs.ledger.wallet() == 15000 &&
        quick.jobs.careers[0].qualified == 1);
  auto premium = game.state().line;
  for (unsigned i = 0; i < 10; ++i)
    factory(premium, game.site.plant, 12000, 0);
  CHECK(premium.jobs.ledger.wallet() == 180000 &&
        premium.jobs.careers[0].qualified == 10);
}
void waterfrontOrder(Employment &jobs, Waterfront &yard, Occupation role) {
  using enum WorkInput;
  auto &stations = order(role).stations;
  CHECK(Waterfront::offer(stations.front()) == role);
  for (auto p : stations)
    CHECK(Waterfront::contains(p) && Waterfront::passable(p));
  auto act = [&](unsigned station, WorkInput cmd) {
    yard.act(jobs, stations[station], cmd);
  };
  auto prior = jobs.ledger.wallet();
  act(0, Claim);
  CHECK(jobs.task.stage == Stage::Claimed && jobs.task.owner == role);
  CHECK(!jobs.switchTo(Miner));
  auto key = jobs.key();
  act(0, Prepare);
  act(1, Pause);
  act(1, Measure);
  CHECK(jobs.task.pauses && jobs.task.stage == Stage::Reserved);
  act(1, Pause);
  if (role == ForkliftOperator) {
    act(1, Measure);
    CHECK(jobs.task.stage == Stage::Reserved);
    for (unsigned i = 0; i < 100; ++i)
      yard.throttle(jobs.task, 1);
    CHECK(yard.vehicle(role) == stations[1]);
  }
  act(1, Measure);
  CHECK(jobs.task.stage == Stage::Clamped);
  if (role == ForkliftOperator || role == TruckDriver) {
    act(2, Execute);
    CHECK(jobs.task.stage == Stage::Clamped && Waterfront::driving(jobs.task));
    for (unsigned i = 0; i < 1200; ++i)
      yard.throttle(jobs.task, 1);
    CHECK(yard.vehicle(role) == stations[2]);
  }
  act(2, Defect);
  for (unsigned attempt = 1; attempt <= 2; ++attempt) {
    act(2, Execute);
    act(3, Check);
    CHECK(jobs.task.stage == Stage::Rework && jobs.task.retries == attempt);
    CHECK(jobs.ledger.wallet() == prior && jobs.key() == key);
    act(2, Measure);
  }
  act(2, Defect);
  act(2, Execute);
  act(3, Check);
  CHECK(jobs.task.stage == Stage::AwaitingInspection &&
        jobs.ledger.wallet() == prior);
  act(3, Sign);
  auto paid = jobs;
  for (unsigned i = 0; i < 10; ++i)
    act(3, Sign);
  CHECK(jobs == paid && jobs.key() == key && jobs.task.stage == Stage::Settled);
}

void routes(industrial::Commute &game, Occupation job) {
  auto &s = game.state();
  auto &jobs = s.line.jobs;
  if (driver(job)) {
    auto line =
        job == BusDriver ? transport::Service::B2 : transport::Service::Metro;
    auto &route = game.network.line(line);
    auto &d = s.mobility.duty;
    d.begin(jobs, line, 0);
    Id tick = job == BusDriver ? 16911 : 111;
    for (unsigned leg = 0; leg < 2; ++leg) {
      d.confirm(jobs, transport::service(route, tick));
      tick += transport::dwellTicks + route.edges[leg].ticks;
      d.confirm(jobs, transport::service(route, tick));
    }
  } else if (job == HsrDriver) {
    auto &run = s.journey.duty;
    auto &plan = game.corridor.express;
    run.tick = 108;
    run.claim(jobs, run.motion(plan));
    run.dispatch(run.motion(plan), false);
    for (unsigned i = 0; i < plan.cycle(); ++i) {
      auto m = run.motion(plan);
      if (m.returning && m.open())
        break;
      if ((m.progress() > 5800 && !run.limited) ||
          (m.progress() > 19300 && !run.automaticStop))
        run.brake(m);
      run.step(jobs, plan, false, true);
    }
    CHECK(run.handoff(jobs, run.motion(plan)) == 10000);
  } else {
    CHECK(job == AirlinePilot);
    auto &pilot = s.voyage.flight.pilot;
    auto &a = game.air;
    pilot.claim(jobs, a, 1);
    pilot.confirm(a.pose(a.lineup + 2006, false));
    pilot.confirm(a.pose(a.liftoff + a.climb + 1, false));
    for (double height : {300., 12.})
      for (Id t = a.landing - 9900; t < a.landing; ++t) {
        auto m = a.pose(t, false);
        if (m.altitude <= height) {
          pilot.confirm(m);
          break;
        }
      }
    CHECK(pilot.settle(jobs, 1) == 10000);
  }
}

void qualify(industrial::Commute &game, Occupation role, unsigned unit) {
  auto &s = game.state();
  auto &jobs = s.line.jobs;
  auto before = jobs.careers;
  auto paid = jobs.ledger.wallet();
  auto i = unsigned(role);
  CHECK(jobs.switchTo(role) && jobs.offer(10000).base == base[i]);
  if (!fieldWork(role)) {
    factory(s.line, game.site.plant, 10000, 0);
  } else if (unit == 20 && waterfront(role)) {
    waterfrontOrder(jobs, s.worksite, role);
  } else if (unit == 20 &&
             (driver(role) || role == HsrDriver || role == AirlinePilot)) {
    routes(game, role);
  } else if (unit == 20 && technician(role)) {
    using enum Station;
    s.controls.pumpFault = role == MechanicalTechnician;
    for (auto at : {Switchyard, Switchyard, Cooling, Turbine, Control, Control})
      s.inspection.use(role == MechanicalTechnician ? Pump : at, jobs,
                       s.controls, s.chain, game.power());
    CHECK(!s.controls.pumpFault);
  } else {
    // Exercise the shared acceptance path for prior experience, with the
    // corresponding persistent ore depletion and delivery on mining tasks.
    jobs.claim(10000);
    if (role == Miner)
      CHECK(game.field.mine.seam.extract(s.mined, 1));
    for (auto next : {Stage::Reserved, Stage::Clamped, Stage::Running,
                      Stage::AwaitingInspection})
      jobs.advance(next);
    if (role == LabResearcher)
      CHECK(underground::scan(jobs.task.instance, false).passes());
    jobs.accept(10000);
    if (role == Miner)
      s.chain.deliverCart();
  }
  CHECK(jobs.task.owner == role && jobs.task.stage == Stage::Settled);
  CHECK(jobs.task.quote.skill == 10000 &&
        jobs.ledger.wallet() == paid + base[i]);
  auto balance = jobs.ledger.wallet();
  auto key = jobs.key();
  for (unsigned n = 0; n < 10; ++n)
    CHECK(jobs.accept(10000).credit == base[i]);
  CHECK(jobs.key() == key && jobs.ledger.wallet() == balance &&
        jobs.ledger.payroll() == -balance);
  ++before[i].qualified;
  before[i].xp += 10;
  CHECK(jobs.careers == before && jobs.careers[i].qualified == unit);
  CHECK(jobs.careers[i].level() == (unit == 20 ? 2u : 1u));
}
// Compare the same inspection with and without a minute on manual
// hold. Keep failed and successful submissions on the same frozen quote.
void contractMatrix(industrial::Commute &game) {
  for (unsigned i = 0; i < base.size(); i++) {
    auto settle = [&](bool rest) {
      auto line = game.state().line;
      auto &jobs = line.jobs;
      CHECK(jobs.switchTo(Occupation(i)));
      jobs.claim(10000);
      auto quote = jobs.task.quote;
      auto key = jobs.key();
      jobs.advance(Stage::Reserved);
      for (unsigned attempt = 0; attempt < 3; attempt++) {
        jobs.advance(Stage::Clamped);
        jobs.advance(Stage::Running);
        if (rest) {
          jobs.task.pauses = bit(PauseReason::Manual);
          auto before = jobs;
          for (unsigned tick = 0; tick < 3600; ++tick)
            line.step();
          CHECK(jobs == before);
          jobs.task.pauses = 0;
        }
        jobs.advance(Stage::AwaitingInspection);
        if (attempt < 2) {
          jobs.reject();
          CHECK(!jobs.careers[i].qualified && !jobs.ledger.wallet() &&
                jobs.key() == key);
        }
      }
      for (int n = 0; n < 10; ++n)
        CHECK(jobs.accept(10000).credit == base[i]);
      CHECK(jobs.task.quote == quote && jobs.careers[i].qualified == 1 &&
            jobs.ledger.entries().size() == 1 && jobs.task.retries == 2);
      return jobs;
    };
    CHECK(settle(false) == settle(true));
  }
}
void matrix(const std::filesystem::path &slot) {
  industrial::Commute game(slot);
  robotPay(game);
  contractMatrix(game);
  CHECK(catalog.size() == base.size() &&
        std::set<std::string_view>(catalog.begin(), catalog.end()).size() ==
            15);
  CHECK(freightQuote(CargoClass::Local) == 30000 &&
        freightQuote(CargoClass::Industrial) == 120000 &&
        freightQuote(CargoClass::Oversize) == 300000);
  auto &s = game.state();
  auto &jobs = s.line.jobs;
  for (unsigned i = 0; i < base.size(); ++i) {
    CHECK(trade(Occupation(i)).title == catalog[i]);
    for (unsigned k = 1; k <= 19; ++k)
      qualify(game, Occupation(i), k);
    auto &c = jobs.careers[i];
    auto exam = i % 8 + 1;
    c.recordExam(exam);
    c.recordExam(exam);
    CHECK(c.exams == (1u << (exam - 1)) && c.level() == 1 &&
          c.skill() == 10000);
  }
  game.save();
  industrial::Commute loaded(slot);
  CHECK(loaded.state() == s);
  auto &r = loaded.state();
  auto &j = r.line.jobs;
  for (unsigned i = 0; i < base.size(); ++i) {
    qualify(loaded, Occupation(i), 20);
    CHECK(j.offer(10000).skill == 10500 &&
          j.careers[i].exams == (1u << (i % 8)));
  }
  auto total = 20 * std::accumulate(base.begin(), base.end(), Cents{});
  CHECK(j.ledger.entries().size() == 300 && j.ledger.wallet() == total);
  CHECK(r.line.stock.shipped == 40 &&
        r.mined.at(loaded.field.mine.seam.id) == 20);
  auto prior = j;
  // Eight hours of inactive workshop time. No attendance-based pay.
  for (unsigned i = 0; i < 8 * 3600 * 60; ++i)
    r.line.step();
  r.chain.advance(8 * 3600 / 2, loaded.power());
  CHECK(j == prior);
  for (auto flag :
       {&energy::Controls::brownout, &energy::Controls::waterCut,
        &energy::Controls::sewerCut, &energy::Controls::pumpFault,
        &energy::Controls::freightCut, &energy::Controls::shutdown}) {
    r.controls.*flag = true;
    for (int i = 0; i < 120; ++i)
      loaded.step({});
    CHECK(j == prior && r.line.service.regional);
    r.controls.*flag = false;
    loaded.step({});
    CHECK(j == prior);
  }
  auto &v = r.voyage;
  v.mode = transport::Carrier::Ferry;
  v.vehicle = v.identity(loaded.air);
  r.feet = loaded.travelFrame(r).world(v.local);
  auto start = r.tick;
  loaded.step({.action = industrial::Command::Power});
  CHECK(loaded.fast && r.tick == start + 24);
  for (int i = 0; i < 180; ++i)
    loaded.step({});
  CHECK(j == prior && r.tick == start + 181 * 24);
  loaded.save();
  industrial::Commute restored(slot);
  CHECK(restored.state() == r && restored.state().line.jobs == prior);
  std::cout << "occupations=" << base.size()
            << " receipts=" << j.ledger.entries().size() << " cents=" << total
            << " accelerated_ticks=" << r.tick - start << '\n';
}
} // namespace
int main() {
  namespace fs = std::filesystem;
  auto dir =
      fs::temp_directory_path() / ("omg-careers-" + std::to_string(getpid()));
  CHECK(fs::create_directory(dir));
  matrix(dir / "world");
  fs::remove_all(dir);
}
