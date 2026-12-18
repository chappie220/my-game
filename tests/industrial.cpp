#include "game/industrial/commute.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <unistd.h>
namespace {
using namespace omg;
using namespace industry;
using namespace employment;
#define REQUIRE(test)                                                          \
  do {                                                                         \
    if (!(test))                                                               \
      throw std::runtime_error(std::string("failed: ") + #test + " line " +    \
                               std::to_string(__LINE__));                      \
  } while (false)
template <class F> void rejects(F fn) {
  try {
    fn();
  } catch (const std::exception &) {
    return;
  }
  throw std::runtime_error("expected rejection");
}
void siteTest() {
  auto a = architecture::manufacturing(1);
  auto b = architecture::manufacturing(4);
  auto x = architecture::select(a);
  std::ranges::reverse(b.buildings);
  std::ranges::reverse(b.plants);
  auto y = architecture::select(b);
  REQUIRE(x.plant.id == y.plant.id && x.plant.operational && x.plant.freight);
  REQUIRE(x.bus.edges == y.bus.edges && x.bus.id == y.bus.id);
  REQUIRE(x.bus.fits(a.graph));
  for (unsigned k = 0; k < 2; ++k) {
    auto &r = x.rooms[k];
    REQUIRE(r.building == y.rooms[k].building);
    REQUIRE(!r.clear({0, 0}, false));
    auto last = r.world({0, -r.approach});
    REQUIRE(glm::distance(city::Point(last), x.bus.stops[k].platform) < .1);
    for (double i = -r.approach; i < 3.8; i += .045) {
      REQUIRE(r.clear({0, i}, true));
      auto pos = r.world({0, i});
      REQUIRE(glm::distance(pos, last) < .05);
      last = pos;
    }
  }
  for (auto &p : b.plants)
    p.operational = false;
  rejects([&] { architecture::select(b); });
}
void transportTest() {
  auto s = architecture::manufacturing();
  auto route = architecture::select(s).bus;
  REQUIRE(transport::halfLength >= 4.2 && transport::halfWidth >= 1.21);
  for (double row : transport::seatRows) {
    REQUIRE(transport::cabinClear({row, 0}));
    for (double x : transport::axles)
      REQUIRE(std::abs(row - x) > transport::tyreRadius + .34);
  }
  for (auto &stop : route.stops)
    REQUIRE(std::abs(glm::dot(stop.platform - stop.center, stop.forward) -
                     transport::doorX) < 1e-7);
  double minRadius = std::numeric_limits<double>::infinity();
  for (auto &leg : route.legs)
    for (size_t i = 1; i + 1 < leg.size(); ++i) {
      auto a = city::Point(leg[i].p - leg[i - 1].p);
      auto b = city::Point(leg[i + 1].p - leg[i].p);
      double cross = std::abs(a.x * b.y - a.y * b.x);
      if (cross > 1e-10)
        minRadius = std::min(minRadius, glm::length(a) * glm::length(b) *
                                            glm::length(a + b) / (2 * cross));
    }
  std::cout << "Minimum radius (m): " << minRadius << '\n';
  REQUIRE(std::isfinite(minRadius) && minRadius >= transport::minimumRadius);
  REQUIRE(transport::halfDoor * (1 - std::cos(transport::foldAngle)) >=
          transport::doorClearance + .24);
  transport::Bus b;
  REQUIRE(b.access(0, 0, false) == transport::Access::Closed);
  for (int i = 0; i < 54; ++i)
    b.step(route, false);
  REQUIRE(b.access(0, 0, true) == transport::Access::Blocked);
  REQUIRE(b.access(0, 0, false) == transport::Access::Ready);
  REQUIRE(b.access(1, 0, false) == transport::Access::WrongStop);
  REQUIRE(b.access(0, 3, false) == transport::Access::TooFar);
  unsigned arrivals = 0;
  double turn = 0, grade = 0;
  auto prev = route.pose(0, 0);
  for (int i = 0; i < 60000 && arrivals < 2; ++i) {
    auto old = b.leg;
    b.step(route, false);
    if (b.leg != old)
      ++arrivals;
    auto f = route.pose(b.leg, b.distance);
    REQUIRE(glm::distance(f.origin, prev.origin) < .101);
    turn += glm::length(f.axes[0] - prev.axes[0]);
    grade = std::max(grade, std::abs(f.axes[0].z));
    if (b.speed > 0)
      REQUIRE(b.access(b.leg, 0, false) == transport::Access::Moving);
    V q{.3, .13, .34};
    V origin{6.e6, -3.e6, 1.e7};
    auto shifted = f;
    shifted.origin -= origin;
    REQUIRE(glm::distance(shifted.local(f.world(q) - origin), q) < 1.e-7);
    prev = f;
  }
  REQUIRE(arrivals == 2 && turn > 3. && grade > 0);
}
struct Rig {
  city::Plant p;
  Line line;
  Rig() {
    auto s = architecture::manufacturing();
    p = architecture::select(s).plant;
    line = Line::open(p);
  }
  Result run(Action a, unsigned q = 10000) {
    auto result = line.act(a, p, q);
    REQUIRE(line.stock.conserved());
    return result;
  }
  void doSteps(std::initializer_list<Action> steps) {
    for (auto a : steps)
      REQUIRE(run(a) == Result::Changed);
  }
  void start() {
    using enum Action;
    doSteps({Claim, SelectPart, Reserve, SelectFixture, Clamp, Run});
  }
  void complete() {
    for (unsigned i = 0; i < Robot::duration; ++i)
      line.step();
    REQUIRE(line.jobs.task.stage == Stage::AwaitingInspection);
  }
  void earn(unsigned q = 10000) {
    start();
    complete();
    REQUIRE(run(Action::Submit, q) == Result::Paid);
  }
};
void robotTest() {
  Rig r;
  using enum Action;
  r.doSteps({Claim, SelectPart, Reserve, SelectFixture, SelectFixture});
  REQUIRE(r.run(Clamp) == Result::Mismatch);
  r.doSteps({SelectFixture, Clamp, Run});
  auto prev = r.line.robot;
  Joints speed{};
  for (unsigned i = 0; i < Robot::duration; ++i) {
    r.line.step();
    auto next = r.line.robot;
    auto pose = forward(next.angles);
    REQUIRE(pose.intersects(pose.tcp, .01));
    REQUIRE(glm::distance(forward(prev.angles).tcp, pose.tcp) < .08);
    for (int j = 0; j < 6; ++j) {
      double v = (next.angles[j] - prev.angles[j]) * 60;
      REQUIRE(std::abs(v) <= arm[j].velocity &&
              std::abs(v - speed[j]) * 60 <= arm[j].acceleration);
      speed[j] = v;
    }
    prev = next;
  }
  REQUIRE(r.line.stock.awaiting == 1 && r.line.stock.conserved());
  REQUIRE(prev.angles == Robot::at(0).angles);
  rejects([] { forward({4., 0, 0, 0, 0, 0}); });
  rejects([] { Robot::at(Robot::duration + 1); });
}
void moneyTest() {
  using namespace economy;
  REQUIRE(piecework({101}, 5000) == 51 && piecework({-101}, 5000) == -51);
  REQUIRE(piecework({INT64_MIN}, 10000) == INT64_MIN);
  rejects([] { piecework({INT64_MAX}, 10001); });
  rejects([] { piecework({INT64_MAX, UINT32_MAX, UINT32_MAX}, UINT32_MAX); });
  Ledger book;
  economy::Key key{1, 1, 1};
  book.post(key, 15000);
  book.post(key, 15000);
  REQUIRE(book.entries().size() == 1 && book.wallet() == 15000 &&
          book.payroll() == -15000);
  rejects([&] { book.post(key, 15001); });
  rejects([&] { book.post({1, 2, 1}, INT64_MAX); });
  REQUIRE(book.wallet() == 15000 && book.entries().size() == 1);
  book.reverse(key);
  book.reverse(key);
  REQUIRE(book.wallet() == 0 && book.payroll() == 0 &&
          book.entries().at(key).reversed);
  Rig r;
  auto idle = r.line.jobs;
  for (int day = 0; day < 4; ++day)
    for (int i = 0; i < 86400 * 60; ++i)
      r.line.step();
  REQUIRE(idle == r.line.jobs);
  auto delayed = r;
  r.earn();
  REQUIRE(robotOperator.parts == 100 && r.line.jobs.ledger.wallet() == 15000 &&
          r.line.jobs.careers[0].qualified == 1);
  delayed.start();
  delayed.doSteps({Action::Pause});
  for (int i = 0; i < 50000; ++i)
    delayed.line.step();
  delayed.doSteps({Action::Pause});
  delayed.complete();
  REQUIRE(delayed.run(Action::Submit) == Result::Paid);
  REQUIRE(delayed.line.jobs == r.line.jobs);
  Rig batch;
  for (int i = 0; i < 10; ++i)
    batch.earn(12000);
  REQUIRE(batch.line.jobs.ledger.wallet() == 180000 &&
          batch.line.jobs.careers[0].qualified == 10);
}
void employmentTest() {
  Rig r;
  auto &j = r.line.jobs;
  using enum Action;
  r.start();
  r.complete();
  auto key = j.key();
  for (int i = 0; i < 2; ++i) {
    REQUIRE(r.run(Submit, 0) == Result::Rejected);
    REQUIRE(j.ledger.wallet() == 0 && j.task.stage == Stage::Rework &&
            j.key() == key);
    r.doSteps({Clamp, Run});
    r.complete();
  }
  REQUIRE(r.run(Submit) == Result::Paid);
  for (int i = 0; i < 10; ++i)
    REQUIRE(r.run(Submit) == Result::Duplicate);
  REQUIRE(j.ledger.entries().size() == 1 && j.ledger.wallet() == 15000 &&
          j.careers[0].qualified == 1);
  r.doSteps({Claim, SelectPart, Reserve, Abandon});
  REQUIRE(!r.line.stock.reserved && r.line.stock.available == 11 &&
          j.ledger.wallet() == 15000);
  r.earn();
  REQUIRE(j.key() != key);
  j.ledger.post(key, 15000);
  REQUIRE(j.ledger.wallet() == 30000);
  for (int i = 2; i < 19; ++i) {
    r.doSteps({Ship, Deliver});
    r.earn();
  }
  REQUIRE(j.careers[0].level() == 1);
  j.careers[0].recordExam(1);
  REQUIRE(j.careers[0].level() == 1);
  r.start();
  auto frozen = j.task.quote;
  r.doSteps({Pause, Pause});
  r.complete();
  REQUIRE(r.run(Submit) == Result::Paid);
  REQUIRE(j.task.quote == frozen && j.careers[0].level() == 2 &&
          j.careers[0].qualified == 20 && j.careers[0].exams == 1);
  for (unsigned i = 0; i < 8; ++i)
    REQUIRE(Career{thresholds[i]}.level() == i + 1);
}
void outages() {
  Rig r;
  r.start();
  auto &l = r.line;
  auto &u = l.service;
  auto saved = u;
  for (int i = 0; i < 100; ++i)
    l.step();
  auto before = l.robot;
  auto verify = [&](PauseReason why) {
    l.refresh(r.p);
    REQUIRE(l.jobs.task.pauses & bit(why));
    l.step();
    REQUIRE(l.robot == before);
  };
  u.power = 0;
  verify(PauseReason::Power);
  u.water = 0;
  verify(PauseReason::Water);
  u.sewage = 0;
  verify(PauseReason::Sewage);
  u.freight = false;
  verify(PauseReason::Freight);
  u.fault = true;
  verify(PauseReason::Fault);
  u.intrusion = true;
  verify(PauseReason::Intrusion);
  u = saved;
  u.fault = true;
  verify(PauseReason::Fault);
  u = saved;
  l.refresh(r.p);
  r.complete();
  REQUIRE(r.run(Action::Submit) == Result::Paid);
  l.stock.capacity = 1;
  r.doSteps({Action::Claim});
  before = l.robot;
  verify(PauseReason::Full);
  r.doSteps({Action::Ship});
  r.doSteps({Action::Abandon});
  for (int i = 0; i < 11; i++) {
    r.earn();
    r.doSteps({Action::Ship});
  }
  r.doSteps({Action::Claim});
  verify(PauseReason::Stockout);
  r.doSteps({Action::Deliver});
  REQUIRE(!l.jobs.task.pauses);
  u.shutdown = true;
  verify(PauseReason::Shutdown);
  REQUIRE(l.jobs.ledger.wallet() == 180000 && l.stock.conserved());
}
void resume() {
  namespace fs = std::filesystem;
  auto folder =
      fs::temp_directory_path() / ("omg-commute-" + std::to_string(getpid()));
  REQUIRE(fs::create_directory(folder));
  auto file = folder / "slot";
  industrial::Commute g(file);
  for (int i = 0; i < 7; ++i)
    g.replay(i);
  g.step({.action = industrial::Command::Career});
  REQUIRE(g.state().line.jobs.occupation == Occupation::BusDriver);
  g.replay(7);
  g.save();
  auto before = g.state();
  REQUIRE(before.line.jobs.ledger.entries().size() == 1);
  auto invalid = *planet::loadWorld(file, {});
  ++invalid.industrial->line.stock.available;
  rejects([&] { planet::saveWorld(file, {}, invalid); });
  g.step({});
  g.save();
  std::ofstream(file, std::ios::trunc) << "torn";
  industrial::Commute resumed(file);
  REQUIRE(resumed.state() == before);
  auto &jobs = resumed.state().line.jobs;
  REQUIRE(jobs.careers[1].qualified == 0 && jobs.careers[0].qualified == 1 &&
          jobs.ledger.wallet() == 15000);
  resumed.save();
  REQUIRE(!planet::loadWorld(file, {})->recovered);
  fs::remove_all(folder);
}
} // namespace
int main(int argc, char **argv) {
  if (argc != 2)
    throw std::invalid_argument("test name required");
  const std::map<std::string_view, void (*)()> tests{
      {"industrial.site", siteTest},
      {"transport.bus_roundtrip", transportTest},
      {"industry.robot_cycle", robotTest},
      {"economy.piecework", moneyTest},
      {"employment.rework", employmentTest},
      {"industrial.outages", outages},
      {"industrial.resume", resume}};
  tests.at(argv[1])();
}
