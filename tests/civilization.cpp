#include "engine/industry/civilization.hpp"
#include "engine/world/fidelity.hpp"
#include "game/industrial/commute.hpp"
#include <iostream>
#include <set>
#include <sstream>
#include <sys/resource.h>
#include <type_traits>
namespace {
using namespace omg;
using namespace industry;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " at " +                      \
                               std::to_string(__LINE__));                      \
  } while (false)

struct Writer {
  std::ostringstream data;
  unsigned lines{};
  void row(auto... fields) {
    ((data << fields << ' '), ...);
    data << '\n';
    ++lines;
  }
};
struct Reader {
  std::istringstream data;
  void row(auto &...fields) { CHECK((data >> ... >> fields)); }
};
Civilization resume(const Civilization &c) {
  Writer w;
  c.rows(w);
  CHECK(w.lines == Civilization::rowCount);
  Reader r{std::istringstream(w.data.str())};
  Civilization loaded;
  loaded.rows(r);
  CHECK(loaded.conserved() && loaded == c);
  return loaded;
}
struct Region {
  SupplyChain chain;
  transport::Cargo rail;
  transport::Shipping ship;
  Civilization c;
  Id loadedLegs{}, passengers{};
  bool operator==(const Region &) const = default;
};

void checkRegion(const Region &s) {
  CHECK(s.c.conserved() && s.c.suppliedBy(s.chain) && s.chain.conserved());
  CHECK(s.rail.exported == s.rail.load + s.rail.harborStock + s.ship.tons +
                               s.ship.delivered + s.c.harborSteel);
  CHECK(s.c.alpineSteel <= s.ship.delivered);
  CHECK(s.c.markets[0].net + s.c.markets[1].net + s.c.markets[2].net == 0);
}
void advanceTrade(Region &s, const industrial::Commute &game) {
  auto power = game.distribution.run(game.site.plant, game.state().controls,
                                     s.chain.load());
  CHECK(power.reasons == 0);
  using enum transport::Service;
  for (auto mode : {B2, B3, Metro}) {
    auto &line = game.network.line(mode);
    for (unsigned v = 0; v < line.fleet; v++) {
      auto now = s.c.steps * 120;
      auto a = transport::service(line, now, v),
           b = transport::service(line, now + 120, v);
      CHECK(b.load <= line.capacity);
      if (a.leg != b.leg) {
        CHECK((a.leg + 1) % line.edges.size() == b.leg &&
              a.run + (b.leg == 0) == b.run);
        ++s.loadedLegs;
        s.passengers += b.load;
      }
    }
  }
  for (unsigned i = 0; i < 120; ++i)
    s.rail.advance(s.chain, game.corridor.goods, false);
  s.ship.advance(game.air, 120, false);
  s.chain.advance(1, power);
  s.c.advance(s.chain, power, s.rail, s.ship, game.air);
  if (s.c.steps % Civilization::shift == 0)
    checkRegion(s);
}
void runTrade(Region &s, const industrial::Commute &game, Id until) {
  while (s.c.steps < until)
    advanceTrade(s, game);
  checkRegion(s);
}
void scheduledTrade(Region &s, const industrial::Commute &game, Id until) {
  using enum world::Fidelity;
  auto before = s.c.steps;
  world::Controller controller;
  world::Schedule scheduler{Local, before};
  constexpr std::array distances{30., 200., 1200., 16000., 45000.};
  std::array<unsigned, 5> visits{};
  Id calls = 0, handoffs = 0;
  bool batched = false;
  auto advance = [&](Id step) {
    CHECK(step == s.c.steps + 1);
    advanceTrade(s, game);
    ++calls;
  };
  // The non-aligned transition period leaves a partial batch on every
  // distant-to-local handoff. The last flush must be idempotent too.
  for (Id now = before + 1; now <= until; ++now) {
    auto tier =
        controller.select(distances[((now - before - 1) / 137) % 5], 1., 0.);
    ++visits[unsigned(tier)];
    bool changed = tier != scheduler.tier;
    if (changed)
      ++handoffs;
    scheduler.update(now, tier, advance);
    if (changed)
      CHECK(scheduler.through == now);
    CHECK(s.c.steps == scheduler.through && s.c.steps <= now);
    batched |= now > s.c.steps;
  }
  scheduler.update(until, Local, advance, true);
  scheduler.update(until, Distant, advance, true);
  CHECK(s.c.steps == until && calls == until - before && handoffs > 10 &&
        batched);
  for (auto n : visits)
    CHECK(n > 0);
  checkRegion(s);
  std::cout << "handoffs=" << handoffs << " updates=" << calls << '\n';
}
void controller() {
  using enum world::Fidelity;
  world::Controller c;
  CHECK(c.select(50, 1., 0) == Local && c.select(51, 1., 0) == Street);
  CHECK(c.select(300, 1., 0) == Street && c.select(301, 1., 0) == District);
  CHECK(c.select(2000, 1., 0) == District && c.select(2001, 1., 0) == Region);
  CHECK(c.select(20000, 1., 0) == Region && c.select(20001, 1., 0) == Distant);
  CHECK(c.select(270, -1., 0) == District);
  CHECK(c.select(650, 1., 100) == Street &&
        c.select(650, -1., 100) == District);
  auto high = c.budget();
  for (int i = 0; i < 80; ++i)
    c.observe(.06);
  CHECK(c.budget().range < high.range && c.budget().shadow < high.shadow &&
        c.select(250, 1., 0) == District);
  for (int i = 0; i < 80; ++i)
    c.observe(.01);
  CHECK(c.budget().detail == high.detail && c.select(250, 1., 0) == Street);
  c.quality = world::Quality::Medium;
  auto mid = c.budget();
  c.quality = world::Quality::Low;
  auto low = c.budget();
  CHECK(low.uploadMiB < mid.uploadMiB && mid.uploadMiB < high.uploadMiB &&
        low.range < mid.range && mid.range < high.range);
}
void trade() {
  CHECK(regionProfiles().size() == 9);
  std::set<std::string_view> names;
  for (auto &profile : regionProfiles()) {
    names.insert(profile.name);
    unsigned boosted = 0;
    for (unsigned i = 0; i < unsigned(Sector::Count); ++i)
      boosted += profile.capacity(Sector(i)) > 1;
    CHECK(boosted == 4);
  }
  CHECK(names.size() == 9);
  CHECK(tradeCenter(TradeCity::Industrial).profile.capacity(Sector::Mining) ==
        2);
  CHECK(tradeCenter(TradeCity::Harbor).profile.capacity(Sector::Refining) == 2);
  CHECK(tradeCenter(TradeCity::Alpine).profile.capacity(Sector::Electronics) ==
        2);
  industrial::Commute game({});
  Region s;
  auto power = game.power();
  CHECK(!power.reasons);
  auto blocked = power;
  blocked.reasons = bit(PauseReason::Power);
  for (unsigned i = 0; i < Civilization::shift; ++i)
    s.c.advance(s.chain, blocked, s.rail, s.ship, game.air);
  CHECK(!s.c.status().batches);
  // First two F2 arrivals remain available for the manual C1 sailing.
  runTrade(s, game, 2400);
  CHECK(s.c.status().air.inTransit && s.rail.harborStock == 12 &&
        !s.c.harborSteel);
  CHECK(s.ship.load(s.rail) && !s.ship.load(s.rail));
  auto before = s;
  blocked.reasons = bit(PauseReason::Freight);
  for (unsigned i = 0; i < Civilization::shift; ++i)
    s.c.advance(s.chain, blocked, s.rail, s.ship, game.air);
  before.c.steps += Civilization::shift;
  CHECK(s == before);
  // Save with an outstanding quote, then change the demand index in both runs.
  auto &chips = s.c.contracts[5];
  CHECK(chips.pending.id == 1);
  auto quote = chips.pending;
  s.chain.market.demandBP = 11500;
  auto loaded = s;
  loaded.c = resume(s.c);
  runTrade(s, game, s.c.steps + quote.eta);
  CHECK(chips.settled == quote.id &&
        chips.turnover == quote.price * quote.lots);
  // Three ocean crossings cover the outbound delivery, production overseas,
  // and the return of finished goods. No player actions are needed.
  static_assert(std::is_trivially_copyable_v<Civilization>);
  auto peak = [] {
    struct rusage stat{};
    if (getrusage(RUSAGE_SELF, &stat) != 0)
      throw std::runtime_error("getrusage");
    return stat.ru_maxrss;
  };
  auto end = 3 * transport::Shipping::span(game.air) / 120 + 43200;
  runTrade(s, game, 43200);
  auto warm = peak();
  runTrade(s, game, end);
  scheduledTrade(loaded, game, end);
  std::cout << "rss_day1_peak_KiB=" << warm << " rss_end_peak_KiB=" << peak()
            << '\n';
  CHECK(s.passengers > s.loadedLegs && s.loadedLegs > 0);
  std::cout << "bus_metro_legs=" << s.loadedLegs
            << " passenger_legs=" << s.passengers << std::endl;
  CHECK(s == loaded && s.c.harborSteel > 0 && s.c.alpineSteel == 12);
  std::set<Sector> active;
  for (auto &p : sectorRecipes()) {
    if (!s.c.batches[unsigned(p.output)])
      throw std::runtime_error("idle product " +
                               std::to_string(unsigned(p.output)));
    active.insert(p.sector);
  }
  CHECK(active.size() == 16);
  for (auto &a : s.c.contracts)
    CHECK(a.settled && a.turnover > 0 && a.delivered >= a.settled);
  auto report = s.c.status();
  CHECK(report.npcSales && report.sea.delivered > s.c.alpineSteel &&
        report.rail.delivered > s.c.harborSteel && report.air.delivered);
  auto bad = s.c;
  ++bad.markets[1].stock[0].available;
  CHECK(!bad.conserved());
  bad = s.c;
  ++bad.contracts[1].delivered;
  CHECK(!bad.conserved());
  bad = s.c;
  ++bad.markets[2].net;
  CHECK(!bad.conserved());
  bad = s.c;
  ++bad.contracts[4].pending.id;
  CHECK(!bad.conserved());
  CHECK(!s.c.suppliedBy(SupplyChain{}));
  std::cout << "days=" << end / 43200. << " sectors=" << active.size()
            << " recipes=" << sectorRecipes().size()
            << " batches=" << report.batches << " npc=" << report.npcSales
            << " F2=" << report.rail.delivered << " C1=" << report.sea.delivered
            << " A1=" << report.air.delivered
            << " bytes=" << sizeof(Civilization) << '\n';
}
} // namespace
int main() {
  controller();
  trade();
}
