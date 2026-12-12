#include "engine/settlement/survey.hpp"
#include "engine/environment/world.hpp"
#include <algorithm>
#include <bit>
#include <gtest/gtest.h>
#include <map>
#include <set>

namespace omg::city {
namespace {
struct Scan {
  std::vector<LandSurvey> samples;
  std::vector<RegionProfile> profiles;
  explicit Scan(const PlanningClimate &climate)
      : samples(climate.snapshot->grid().size()), profiles(samples.size()) {}
  void run(const PlanningClimate &climate, unsigned i) {
    profiles[i] = surveyRegion(climate, i, samples[i]);
    classifySurvey(profiles[i], samples[i]);
  }
  void join(const PlanningClimate &climate) {
    finishSurvey(climate, profiles, samples);
  }
};

TEST(LandSurvey, IslandRecoveryDoesNotBorrowWaterOrOverruleHabitat) {
  PlanningClimate c({}, 4);
  Scan a(c);
  const auto &cells = c.snapshot->grid();
  auto baseline = classifyRegions(c);
  for (unsigned i = 0; i < cells.size(); ++i)
    a.run(c, i);
  a.join(c);
  unsigned recovered = 0, eligible = 0, split = 0, dryRegions = 0;
  std::map<Id, double> areas;
  double mapped = 0., land = 0.;
  for (unsigned i = 0; i < cells.size(); ++i) {
    SCOPED_TRACE(i);
    auto &p = a.profiles[i];
    auto &s = a.samples[i];
    EXPECT_EQ(p.id, baseline[i].id);
    EXPECT_EQ(p.tile, planet::locate(p.up, c.level));
    EXPECT_EQ(p.features.area, cells[i].area);
    EXPECT_EQ(s.samples, 25u);
    EXPECT_EQ(s.dry, unsigned(std::popcount(s.dryMask)));
    EXPECT_EQ(s.usable, unsigned(std::popcount(s.usableMask)));
    EXPECT_EQ(s.usableMask & ~s.dryMask, 0u);
    EXPECT_LE(s.buildableArea, s.landArea);
    EXPECT_LE(s.landArea, cells[i].area);
    EXPECT_EQ(!s.dry, !s.landmass);
    EXPECT_EQ((s.dry && cells[i].ocean), s.recovered);
    EXPECT_EQ(p.features.cover == Cover::Ocean, !s.dry);
    if (!s.recovered && s.anchor != 12) {
      EXPECT_TRUE(baseline[i].excluded.empty());
      EXPECT_TRUE(s.usableMask & (1u << s.anchor));
      auto h = planet::sample(c.definition, p.up);
      EXPECT_EQ(h.height, p.features.elevation);
      EXPECT_LE(p.features.slope, .08);
      EXPECT_EQ(p.features.water, baseline[i].features.water);
    } else if (!s.recovered) {
      EXPECT_EQ(p.up, cells[i].up);
      EXPECT_EQ(p.excluded, baseline[i].excluded);
      EXPECT_EQ(p.capacity,
                Id(baseline[i].capacity *
                   std::min(1., s.buildableArea / p.features.area)));
    } else {
      ++recovered;
      auto h = planet::sample(c.definition, p.up);
      EXPECT_LT(h.water, .5);
      EXPECT_EQ(h.height, p.features.elevation);
      EXPECT_EQ(h.vegetation, p.features.vegetation);
      if (p.excluded.empty()) {
        ++eligible;
        EXPECT_TRUE(s.usableMask & (1u << s.anchor));
        EXPECT_GE(p.features.water, minimumRecoveredWater);
        EXPECT_LE(p.capacity, s.buildableArea * 1.e-6 * 240.);
        EXPECT_LE(p.features.slope, .11);
        EXPECT_LT(p.features.flood, .8);
      } else {
        EXPECT_EQ(p.capacity, 0u);
        EXPECT_EQ(p.agriculture, 0.);
      }
    }
    unsigned mask = 0;
    for (auto &component : s.components) {
      EXPECT_EQ(mask & component.mask, 0u);
      EXPECT_GT(component.area, 0.);
      if (component.mask & (1u << s.anchor)) {
        EXPECT_EQ(component.id, s.landmass);
        EXPECT_EQ(component.area, s.massArea);
      }
      auto [it, inserted] = areas.try_emplace(component.id, component.area);
      EXPECT_EQ(it->second, component.area);
      if (inserted)
        mapped += component.area;
      mask |= component.mask;
    }
    EXPECT_EQ(mask, s.dryMask);
    dryRegions += s.dry > 0;
    split += s.components.size() > 1;
    land += s.landArea;
  }
  EXPECT_GT(recovered, 0u);
  EXPECT_GT(eligible, 0u);
  EXPECT_LT(eligible, recovered);
  EXPECT_GT(split, 0u);
  EXPECT_GT(areas.size(), 1u);
  EXPECT_GT(dryRegions, recovered);
  EXPECT_NEAR(mapped, land, land * 1.e-12);
}

TEST(LandSurvey, ReverseParallelReplayAndIndependentRetry) {
  PlanningClimate c({}, 2);
  Scan serial(c), parallel(c);
  unsigned n = serial.samples.size();
  for (unsigned i = 0; i < n; ++i)
    serial.run(c, i);
  serial.join(c);
  TaskSystem workers(3);
  std::vector<Task> pending;
  for (unsigned i = n; i-- > 0;)
    pending.push_back(workers.submit([&, i] { parallel.run(c, i); }));
  for (auto &task : pending)
    task.get();
  for (unsigned i = 0; i < n; ++i) {
    if (i % 3 == 0)
      parallel.run(c, i);
    classifySurvey(parallel.profiles[i], parallel.samples[i]);
  }
  parallel.join(c);
  for (unsigned i = 0; i < n; ++i) {
    auto &a = serial.samples[i], &b = parallel.samples[i];
    EXPECT_EQ(a.landmass, b.landmass);
    EXPECT_EQ(a.massArea, b.massArea);
    EXPECT_EQ(a.links, b.links);
    EXPECT_EQ(a.dryMask, b.dryMask);
    EXPECT_EQ(a.anchor, b.anchor);
    EXPECT_EQ(serial.profiles[i].capacity, parallel.profiles[i].capacity);
    EXPECT_EQ(serial.profiles[i].morphology, parallel.profiles[i].morphology);
  }
  // A failed scan is a gap, never a land bridge. Its address is retained.
  parallel.samples[0] = {};
  auto &p = parallel.profiles[0];
  p = observedCenter(c, 0);
  p.features.cover = Cover::Ocean;
  p.features.protection = 1.;
  classifySurvey(p, parallel.samples[0]);
  parallel.join(c);
  EXPECT_EQ(p.excluded, "ocean");
  EXPECT_TRUE(parallel.samples[0].components.empty());
  parallel.samples.pop_back();
  EXPECT_THROW(parallel.join(c), std::invalid_argument);
}

TEST(LandSurvey, EveryCubeEdgeHasMatchingPortAndWaterBreak) {
  PlanningClimate c({}, 1);
  Scan a(c);
  // All probes dry and isolated except two open lanes per cube edge.
  // Group by physical edge coordinates to verify flips independently of
  // the graph's address arithmetic. The middle lane stays closed.
  using Probe = std::pair<unsigned, unsigned>;
  std::map<std::array<double, 3>, std::vector<Probe>> gates;
  for (unsigned i = 0; i < a.samples.size(); ++i) {
    a.profiles[i] = observedCenter(c, i);
    auto &p = a.profiles[i];
    auto &s = a.samples[i];
    s.samples = s.dry = 25;
    s.dryMask = (1u << 25) - 1;
    classifySurvey(p, s);
    for (unsigned edge = 0; edge < 4; ++edge) {
      if (p.tile.face == c.snapshot->grid()[p.adjacent[edge]].tile.face)
        continue;
      for (unsigned k = 1; k <= 3; ++k) {
        auto x = edge < 2 ? edge * 4 : k;
        auto y = edge < 2 ? k : (edge - 2) * 4;
        unsigned bit = y * 5 + x;
        if (k != 2)
          s.links[edge] |= 1u << bit;
        auto up = planet::direction(p.tile, edge < 2 ? x * 4 : 2 + 3 * k,
                                    edge < 2 ? 2 + 3 * k : y * 4);
        gates[{up.x, up.y, up.z}].emplace_back(i, bit);
      }
    }
  }
  a.join(c);
  ASSERT_EQ(gates.size(), 12u * 2 * 3);
  auto component = [&](Probe address) {
    auto [region, k] = address;
    for (auto &x : a.samples[region].components)
      if (x.mask & (1u << k))
        return x.id;
    return Id{};
  };
  for (auto &[direction, pair] : gates) {
    ASSERT_EQ(pair.size(), 2u);
    auto [region, bit] = pair.front();
    bool open = std::ranges::any_of(a.samples[region].links,
                                    [&](auto b) { return (b >> bit) & 1u; });
    EXPECT_NE(component(pair[0]), 0u);
    EXPECT_EQ(component(pair[0]) == component(pair[1]), open);
  }
}
} // namespace
} // namespace omg::city
