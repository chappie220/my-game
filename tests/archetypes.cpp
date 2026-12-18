#include "engine/architecture/archetypes.hpp"
#include "game/industrial/commute.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>

using namespace omg::architecture;

namespace {
void check(bool ok, std::string_view what, std::string_view name = {}) {
  if (!ok)
    throw std::runtime_error(std::string(name) + " " + std::string(what));
}
void registry() {
  constexpr std::array<unsigned, 12> required{14, 12, 10, 7,  8, 10,
                                              10, 10, 8,  10, 6, 8};
  std::array<unsigned, 12> counts{};
  std::set<std::string_view> names;
  std::set<std::tuple<Massing, Structure, RoofShape, FacadeBay>> shells;
  std::set<std::array<Fixture, 3>> programmes;
  for (auto &a : archetypes()) {
    counts.at(unsigned(a.category))++;
    check(names.insert(a.name).second, "duplicate name", a.name);
    // Independent of dimensions, palette, category, identity and labels.
    check(shells.emplace(a.massing, a.structure, a.roof, a.facade).second,
          "reused envelope", a.name);
    check(programmes
              .insert({a.spaces[0].fixture, a.spaces[1].fixture,
                       a.spaces[2].fixture})
              .second,
          "reused activity layout", a.name);
  }
  for (unsigned i = 0; i < counts.size(); i++)
    check(counts[i] >= required[i], "undersupplied category");
}

bool intersects(const auto &a, const auto &b) {
  return a.lo.x < b.hi.x && b.lo.x < a.hi.x && a.lo.y < b.hi.y &&
         b.lo.y < a.hi.y && a.lo.z < b.hi.z && b.lo.z < a.hi.z;
}
bool contained(const auto &piece, const auto &space) {
  for (int k = 0; k < 3; k++)
    if (!(piece.hi[k] > piece.lo[k] && piece.lo[k] >= space.lo[k] - 1e-8 &&
          piece.hi[k] <= space.hi[k] + 1e-8))
      return false;
  return true;
}
void verify(const ArchetypePlan &p) {
  auto name = p.type.name;
  check(!p.masses.empty() && !p.frame.empty() && !p.roofMembers.empty(),
        "incomplete shell", name);
  unsigned entrances = 0;
  for (auto &b : p.bays) {
    check(b.lo.x >= 0 && b.lo.x < b.hi.x && b.hi.x <= p.width &&
              b.lo.z < b.hi.z,
          "invalid opening", name);
    entrances += b.entrance;
  }
  check(entrances == p.masses.size(), "entrance count", name);
  for (auto &m : p.masses) {
    check(m.lo.x >= 0 && m.lo.y >= 0 && m.hi.x <= p.width &&
              m.hi.y <= p.depth && m.floors > 0,
          "plot overflow", name);
    check(p.type.category == Category::Underground ? m.hi.z < 0 : m.lo.z == 0,
          "elevation", name);
    for (auto &n : p.masses)
      if (&n != &m)
        check(!intersects(n, m), "overlapping volumes", name);
  }
  for (auto &run : p.services)
    check(run.supply == p.type.supply && run.diameter > 0 && run.from != run.to,
          "broken utility", name);
  check(p.services.size() > p.rooms.size(), "missing branches", name);
  std::size_t next = 0;
  for (std::size_t i = 0; i < p.rooms.size(); ++i) {
    auto &r = p.rooms[i];
    check(
        std::ranges::any_of(p.masses, [&](auto &m) { return contained(r, m); }),
        "room escape", name);
    check(r.threshold.y > r.lo.y && r.threshold.y < r.hi.y &&
              (r.threshold.x == r.lo.x || r.threshold.x == r.hi.x),
          "room threshold", name);
    for (std::size_t j = 0; j < i; ++j)
      check(!intersects(r, p.rooms[j]), "room overlap", name);
    auto first = next;
    while (next < p.equipment.size() && p.equipment[next].room == i) {
      auto &f = p.equipment[next];
      check(contained(f, r) && f.fixture == r.use.fixture,
            "fitting escape or substitution", name);
      check(f.lo.x >= r.threshold.x + 1.09 || f.hi.x <= r.threshold.x - 1.09,
            "blocked approach", name);
      for (auto j = first; j < next; ++j)
        check(!intersects(f, p.equipment[j]), "equipment overlap", name);
      ++next;
    }
    check(next > first, "empty room", name);
  }
  check(next == p.equipment.size() && next > 0, "unassigned fixtures", name);
}
void district(std::uint64_t seed) {
  auto lots = generateDistrict(seed);
  check(lots.size() == archetypes().size(), "district cardinality");
  std::set<std::uint64_t> ids;
  std::set<std::string_view> names;
  for (std::size_t i = lots.size(); i-- > 0;) {
    auto &p = lots[i];
    check(names.insert(p.type.name).second && ids.insert(p.id).second,
          "duplicate building", p.type.name);
    auto fresh = generateArchetype(p.type, seed);
    fresh.origin = p.origin;
    check(fresh == p, "order-dependent plan", p.type.name);
    verify(p);
    for (std::size_t j = 0; j < i; ++j) {
      auto &n = lots[j];
      check(n.origin.x + n.width <= p.origin.x ||
                p.origin.x + p.width <= n.origin.x ||
                n.origin.y + n.depth <= p.origin.y ||
                p.origin.y + p.depth <= n.origin.y,
            "district overlap", p.type.name);
    }
  }
}
} // namespace
int main() {
  registry();
  omg::industrial::Commute game({});
  std::set<std::string_view> occupied;
  for (auto &plots :
       {std::span(game.network.blocks), std::span(game.harbor.lots)})
    for (auto &b : plots)
      occupied.insert(b.program().name);
  std::cout << "A+B street programmes=" << occupied.size() << std::endl;
  for (auto &a : archetypes())
    check(occupied.contains(a.name) == (a.category != Category::Underground),
          "zone allocation", a.name);
  for (unsigned i = 0; i < 128; ++i)
    district(i);
  std::cout << archetypes().size()
            << " unique envelopes and activity programmes in 12 categories "
               "over 128 seeds\n";
}
