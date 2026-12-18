#include "engine/architecture/power_site.hpp"
#include "game/industrial/commute.hpp"
#include <iostream>
#include <set>
#include <unistd.h>
namespace {
using namespace omg;
using namespace energy;
using enum economy::Good;
using namespace employment;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " at " +                      \
                               std::to_string(__LINE__));                      \
  } while (false)
void grid() {
  std::set<std::string_view> shapes, units;
  for (unsigned i = 0; i < 8; i++) {
    auto &p = profile(energy::Kind(i));
    CHECK(p.fits(~0u) && !p.fits(0) && p.mw > 0 && p.inputPerMWh > 0);
    shapes.insert(p.hall);
    units.insert(p.equipment);
    Generator gen{energy::Kind(i), 31 + i};
    gen.dispatch(2 * p.mw);
    CHECK(gen.outputMW == p.mw && gen.inputPerHour > 0);
    gen.condition = Condition::Maintenance;
    gen.dispatch(3);
    CHECK(!gen.outputMW);
  }
  CHECK(shapes.size() == 8 && units.size() == 8);
  CHECK(profile(energy::Kind::Coal).fits(Port) &&
        profile(energy::Kind::Coal).fits(Rail));
  Grid network{11, 12, 13, 110, 95};
  Generator g{energy::Kind::Gas, 5};
  auto dispatch = [&]() { return network.run({&g, 1}, 70, 10, 30); };
  auto a = dispatch();
  CHECK(a.state == State::Brownout && a.cause == Cause::Substation &&
        a.campus == 15 && a.shortage == 15);
  network.feederMW = 120;
  network.hvMW = 100;
  CHECK(dispatch().cause == Cause::Transmission);
  g.condition = Condition::Fault;
  CHECK(dispatch().state == State::Blackout &&
        dispatch().cause == Cause::Fault);
  g.condition = Condition::Online;
  network.hvMW = 110;
  CHECK(dispatch().state == State::Normal && g.outputMW == 110);
  industrial::Commute city({});
  auto &s = city.state();
  auto &line = s.line;
  CHECK(city.distribution.grid.terminal == city.site.plant.power.terminal);
  for (auto [flag, why] : {std::pair{&Controls::brownout, PauseReason::Power},
                           {&Controls::pumpFault, PauseReason::Fault},
                           {&Controls::waterCut, PauseReason::Water},
                           {&Controls::sewerCut, PauseReason::Sewage},
                           {&Controls::noTreatment, PauseReason::Treatment},
                           {&Controls::wasteFull, PauseReason::Waste},
                           {&Controls::freightCut, PauseReason::Freight},
                           {&Controls::shutdown, PauseReason::Shutdown}}) {
    s.controls.*flag = true;
    city.step({});
    CHECK(line.jobs.task.pauses & bit(why));
    s.controls.*flag = false;
    city.step({});
    CHECK(!line.jobs.task.pauses);
  }
  using enum industry::Action;
  for (auto x : {Claim, SelectPart, Reserve, SelectFixture, Clamp, Run})
    CHECK(line.act(x, city.site.plant) == industry::Result::Changed);
  s.controls.brownout = true;
  s.controls.pumpFault = true;
  city.step({});
  CHECK(!line.robot.tick);
  s.controls.brownout = false;
  city.step({});
  CHECK(!line.robot.tick);
  s.controls.pumpFault = false;
  city.step({});
  CHECK(line.robot.tick == 1 &&
        industry::operation(line) == industry::Operation::Running);
}
void conservation() {
  industrial::Commute city({});
  auto allocation = city.power();
  industry::SupplyChain c;
  CHECK(c.conserved() && c.route.portal && c.mineOpen);
  auto &line = city.state().line;
  auto &plant = city.site.plant;
  auto held = c.bin(Steel).available;
  auto raw = line.stock.available;
  line.service.regional = bit(PauseReason::Freight);
  CHECK(c.deliverSteel(line, plant) == industry::Delivery::Blocked);
  CHECK(held == c.bin(Steel).available && line.stock.available == raw);
  line.service.regional = 0;
  CHECK(c.deliverSteel(line, plant) == industry::Delivery::Received);
  CHECK(held == c.bin(Steel).available + 1 && line.stock.available == raw + 1);
  CHECK(c.conserved() && line.stock.conserved());
  c.deliverCart();
  c.advance(1, allocation);
  CHECK(c.bin(Ore).inTransit && !c.pendingOre);
  auto distant = c;
  for (unsigned i = 0; i < 400; i++) {
    c.advance(1, allocation);
    CHECK(c.conserved());
  }
  distant.advance(400, allocation);
  CHECK(distant == c);
  for (auto &r : industry::recipes())
    CHECK(c.bin(r.product).produced);
  auto paused = c;
  for (auto why : {PauseReason::Power, PauseReason::Water, PauseReason::Sewage,
                   PauseReason::Freight}) {
    auto blocked = allocation;
    blocked.reasons = bit(why);
    auto snapshot = paused;
    paused.advance(1, blocked);
    CHECK(paused.conserved());
    if (why == PauseReason::Freight)
      CHECK(snapshot.stock == paused.stock && snapshot.route == paused.route);
    for (auto &r : industry::recipes())
      CHECK(paused.work[unsigned(r.product)].blockage & bit(why));
  }
  industry::SupplyChain emergency;
  for (unsigned n = 0; n < economy::commodity(Spares).initial; ++n)
    CHECK(emergency.issue(Spares));
  auto faulted = allocation;
  faulted.reasons = bit(PauseReason::Fault);
  emergency.advance(1, faulted);
  CHECK(emergency.bin(Spares).inTransit == economy::commodity(Spares).initial);
  emergency.advance(2, faulted);
  CHECK(emergency.issue(Spares) && emergency.conserved());
  auto full = industry::SupplyChain{};
  auto &steel = full.stock[unsigned(Steel)];
  steel.imported = economy::commodity(Steel).storage - steel.available;
  steel.available += unsigned(steel.imported);
  full.advance(1, allocation);
  CHECK(full.conserved() && !steel.produced);
  full.advance(24, allocation);
  CHECK(steel.produced);
  c.mineOpen = false;
  auto before = c.bin(Steel).produced;
  c.advance(2500, allocation);
  CHECK(c.bin(Steel).produced > before && c.bin(Ore).available == 0);
  for (auto g : {Steel, Cars, Machinery})
    CHECK(c.work[unsigned(g)].blockage & bit(PauseReason::Stockout));
  auto stalled = c.bin(Cars).produced;
  c.advance(40, allocation);
  CHECK(c.bin(Cars).produced == stalled);
  c.mineOpen = true;
  c.advance(600, allocation);
  CHECK(c.bin(Cars).produced > stalled && c.conserved());
  Employment j;
  auto terms = [&]() {
    return economy::offerBP(c.market, Cars, c.bin(Cars).available);
  };
  j.claim(terms());
  auto quote = j.task.quote;
  c.market.demandBP = 11500;
  CHECK(terms() != quote.difficulty && j.task.quote == quote);
  j.advance(Stage::Abandoned);
  j.claim(terms());
  CHECK(j.task.quote.difficulty == terms());
  auto corrupt = c;
  ++corrupt.stock[0].inTransit;
  CHECK(!corrupt.conserved());
}
void careers() {
  namespace fs = std::filesystem;
  auto dir = fs::temp_directory_path() / ("grid-" + std::to_string(getpid()));
  CHECK(fs::create_directory(dir));
  auto path = dir / "save";
  industrial::Commute g(path);
  for (unsigned i = 0; i < 8; i++)
    g.energyLoop(i);
  auto &s = g.state();
  auto &j = s.line.jobs;
  CHECK(j.ledger.wallet() == 67000 && j.careers[5].qualified == 1 &&
        j.careers[6].qualified == 1);
  CHECK(j.task.retries == 1 && j.accept(10000).credit == 30000);
  for (auto o :
       {Occupation::IndustrialRobotOperator, Occupation::AutomotiveAssembler}) {
    CHECK(j.switchTo(o));
    using enum industry::Action;
    for (auto cmd : {Claim, SelectPart, Reserve, SelectFixture, Clamp, Run})
      CHECK(s.line.act(cmd, g.site.plant) == industry::Result::Changed);
    if (o == Occupation::AutomotiveAssembler)
      for (int n = 0; n < 4; n++)
        CHECK(s.line.act(Tighten, g.site.plant) == industry::Result::Changed);
    else
      for (unsigned n = 0; n < industry::Robot::duration; n++)
        s.line.step();
    CHECK(s.line.act(Submit, g.site.plant) == industry::Result::Paid);
  }
  CHECK(j.switchTo(Occupation::LabResearcher));
  j.claim(10000);
  for (auto stage : {Stage::Reserved, Stage::Clamped, Stage::Running,
                     Stage::AwaitingInspection})
    j.advance(stage);
  j.accept(10000);
  CHECK(j.ledger.wallet() == 172000);
  s.controls.shutdown = true;
  g.step({});
  auto prior = j;
  s.chain.advance(86400, g.power());
  CHECK(j == prior);
  g.save();
  industrial::Commute restored(path);
  CHECK(restored.state() == s);
  for (unsigned i : {0, 2, 3, 4, 5, 6}) {
    auto career = j.careers[i];
    CHECK(career.qualified == 1 && career.xp == 10 && career.level() == 1);
    for (unsigned l = 0; l < thresholds.size(); l++) {
      career.qualified = thresholds[l];
      CHECK(career.level() == l + 1);
    }
  }
  fs::remove_all(dir);
}
} // namespace
int main(int argc, char **argv) {
  CHECK(argc == 2);
  std::map<std::string_view, void (*)()> cases{
      {"energy.grid_and_plants", grid},
      {"industry.supply_chain_conservation", conservation},
      {"employment.multi_career_m4", careers}};
  cases.at(argv[1])();
}
