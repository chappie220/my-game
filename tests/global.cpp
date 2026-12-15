#include "engine/settlement/global.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <numeric>
#include <ranges>
#include <set>
#include <unistd.h>

namespace omg::city {
namespace {
TEST(GlobalSettlement, PopulationLandAndCorridorBudgets) {
  const auto plan = planSettlements();
  ASSERT_EQ(plan.regions.size(), 6u * 16 * 16);
  ASSERT_EQ(plan.land.size(), plan.regions.size());
  std::set<Id> ids;
  std::set<unsigned> occupied;
  std::set<Tier> tiers;
  Id residents = 0;
  for (auto &c : plan.centers) {
    auto &p = plan.regions.at(c.region);
    EXPECT_TRUE(p.excluded.empty());
    EXPECT_TRUE(occupied.insert(c.region).second);
    EXPECT_TRUE(ids.insert(c.id).second);
    EXPECT_GT(c.population, 0u);
    EXPECT_LE(c.population, p.capacity);
    tiers.insert(c.tier);
    residents += c.population;
    auto &l = plan.land[c.region];
    EXPECT_GT(l.rural + l.urban, 0.);
    if (c.tier == Tier::Megacity) {
      EXPECT_GE(c.population, 10000000u);
    }
    if (c.tier == Tier::LargeCity) {
      EXPECT_GE(c.population, 1000000u);
    }
    if (c.tier == Tier::MediumCity) {
      EXPECT_GE(c.population, 200000u);
    }
  }
  EXPECT_EQ(residents, plan.config.population);
  EXPECT_EQ(plan.unallocated, 0u);
  for (auto tier : {Tier::MediumCity, Tier::LargeCity, Tier::Megacity})
    EXPECT_TRUE(tiers.contains(tier));
  unsigned seams = 0;
  for (auto &e : plan.transport.corridors) {
    auto &a = plan.regions.at(e.a);
    auto &b = plan.regions.at(e.b);
    EXPECT_TRUE(ids.insert(e.id).second);
    EXPECT_LT(e.a, e.b);
    EXPECT_TRUE(a.excluded.empty() && b.excluded.empty());
    EXPECT_TRUE(std::ranges::contains(a.adjacent, e.b));
    EXPECT_NEAR(e.meters,
                planet::arcDistance(a.up, b.up, plan.config.world.radius),
                1e-6);
    EXPECT_GE(e.cost, e.meters);
    EXPECT_GT(plan.land[e.a].transport, 0.);
    EXPECT_GT(plan.land[e.b].transport, 0.);
    seams += a.tile.face != b.tile.face;
  }
  EXPECT_GT(seams, 0u);
  for (unsigned i = 0; i < plan.regions.size(); ++i) {
    auto &p = plan.regions[i];
    auto &l = plan.land[i];
    EXPECT_TRUE(ids.insert(p.id).second);
    EXPECT_GE(std::min({l.urban, l.rural, l.farmland, l.transport, l.reserve}),
              0.);
    EXPECT_NEAR(l.urban + l.rural + l.farmland + l.transport + l.reserve,
                p.features.area, p.features.area * 1e-12);
    EXPECT_LE(l.farmland, p.agriculture * p.features.area);
    if (!p.excluded.empty()) {
      EXPECT_DOUBLE_EQ(l.reserve, p.features.area);
    }
  }
}

TEST(GlobalSettlement, SamplingIsContinuousAtFaceEdgesPolesAndCorners) {
  auto plan = planSettlements({{}, 2});
  for (auto &p : plan.regions) {
    auto exact = plan.sample(p.up);
    for (unsigned i = 0; i < 4; ++i)
      EXPECT_NEAR(exact.culture[i], p.culture[i], 1e-12);
  }
  for (unsigned face = 0; face < 6; ++face)
    for (unsigned x : {0u, 8u, 16u})
      for (unsigned y : {0u, 8u, 16u}) {
        auto n = planet::direction({face, 0, 0, 0}, x, y);
        auto delta = glm::dvec3(1., -2., 3.) * 1e-10;
        auto left = plan.sample(n - delta), right = plan.sample(n + delta);
        for (auto group :
             {&RegionalBlend::climate, &RegionalBlend::geography,
              &RegionalBlend::agroEcology, &RegionalBlend::settlement,
              &RegionalBlend::morphology, &RegionalBlend::culture}) {
          const auto &a = left.*group, &b = right.*group;
          EXPECT_NEAR(std::accumulate(a.begin(), a.end(), 0.), 1., 1e-12);
          for (unsigned i = 0; i < 4; ++i)
            EXPECT_NEAR(a[i], b[i], 1.e-7);
        }
      }
  EXPECT_THROW(plan.sample({}), std::invalid_argument);
}

TEST(GlobalSettlement, ReproducibleDemandAndSaturation) {
  GlobalConfig config;
  config.level = 2;
  auto first = planSettlements(config), again = planSettlements(config);
  EXPECT_EQ(first.id, again.id);
  ASSERT_EQ(first.centers.size(), again.centers.size());
  for (auto &c : first.centers | std::views::reverse) {
    auto a = first.local(c.id), b = again.local(c.id);
    EXPECT_EQ(a.key(), b.key());
    ASSERT_TRUE(a.region);
    EXPECT_EQ(a.region->climate, first.climate);
    EXPECT_EQ(a.anchor, first.regions[c.region].up);
    auto invalid = a;
    invalid.region->architecture.height = {};
    EXPECT_THROW(invalid.key(), std::invalid_argument);
    invalid = a;
    ++invalid.world.seed;
    EXPECT_THROW(invalid.key(), std::invalid_argument);
  }
  config.population = 0;
  auto empty = planSettlements(config);
  EXPECT_TRUE(empty.centers.empty());
  EXPECT_TRUE(empty.transport.corridors.empty());
  EXPECT_THROW(empty.local(1), std::out_of_range);
  EXPECT_NE(first.id, empty.id);
  EXPECT_EQ(first.regions.front().id, empty.regions.front().id);
  config.population = 1;
  auto tiny = planSettlements(config);
  ASSERT_EQ(tiny.centers.size(), 1u);
  EXPECT_EQ(tiny.centers[0].tier, Tier::Village);
  EXPECT_EQ(tiny.centers[0].population, 1u);
  config.population = 1000000000000ULL;
  auto full = planSettlements(config);
  ASSERT_GT(full.unallocated, 0u);
  Id sum = full.unallocated;
  for (auto &c : full.centers) {
    auto physical = full.regions[c.region].capacity;
    EXPECT_EQ(c.population, full.land[c.region].transport
                                ? physical
                                : std::min<Id>(physical, 999999));
    sum += c.population;
  }
  EXPECT_EQ(sum, config.population);
  ++config.population;
  EXPECT_THROW(planSettlements(config), std::invalid_argument);
  EXPECT_THROW(planSettlements({{}, 7}), std::invalid_argument);
}

TEST(GlobalSettlement, ReloadAfterPlanDestructionRestoresFarmsAndParcelEdits) {
  GlobalConfig spec;
  spec.world.seed = 0;
  spec.level = 3;
  spec.population = 500000;
  Request a{}, b{};
  {
    auto plan = planSettlements(spec);
    a.config = plan.local(1352963008711160736ULL);
    b.config = plan.local(5351545279960612922ULL);
  }
  a.layers = Lots | Buildings | Streets;
  b.layers = Settlement;
  TaskSystem pool(2);
  ResourceManager catalog(pool);
  Stream stream(catalog);
  stream.request(b);
  auto other = stream.wait();
  EXPECT_FALSE(other->grid);
  stream.request(a);
  auto first = stream.wait();
  ASSERT_FALSE(first->buildings.empty());
  ASSERT_FALSE(first->fields.empty());
  auto parcel = first->buildings.front().parcel;
  auto path = std::filesystem::temp_directory_path() /
              ("omg-region-" + std::to_string(getpid()));
  std::filesystem::remove(path);
  auto edits = readChanges(path, a.config.key());
  appendChange(path, edits, parcel, {true, 0});
  EXPECT_THROW(readChanges(path, b.config.key()), std::runtime_error);
  a.edits = readChanges(path, a.config.key());
  std::filesystem::remove(path);
  auto rebuilt = planSettlements(spec);
  a.config = rebuilt.local(a.config.settlement);
  Stream reloaded(catalog);
  reloaded.request(a);
  auto after = reloaded.wait();
  EXPECT_EQ(after->buildings.size() + 1, first->buildings.size());
  EXPECT_EQ(std::ranges::find(after->buildings, parcel, &Building::parcel),
            after->buildings.end());
  ASSERT_EQ(first->fields.size(), after->fields.size());
  for (size_t i = 0; i < after->fields.size(); ++i) {
    EXPECT_EQ(after->fields[i].id, first->fields[i].id);
    EXPECT_EQ(after->fields[i].boundary, first->fields[i].boundary);
    EXPECT_EQ(after->fields[i].crop, first->fields[i].crop);
  }
  reloaded.request(b);
  EXPECT_EQ(other->site.layout.id, reloaded.wait()->site.layout.id);
}

TEST(GlobalSettlement, BlockFailureRetriesTheSameSiteAcrossLayers) {
  const auto plan = planSettlements();
  Request r{};
  r.config = plan.local(17135675148613900315ULL);
  r.layers = Lots | Buildings | Neighborhoods;
  auto full = generate(r);
  ASSERT_TRUE(full.site.chosen);
  ASSERT_FALSE(full.buildings.empty());
  EXPECT_TRUE(std::ranges::any_of(full.site.candidates, [](const Candidate &a) {
    return a.rejected == "no developable block";
  }));
  r.layers = Settlement;
  auto summary = generate(r);
  EXPECT_EQ(full.site.chosen, summary.site.chosen);
  EXPECT_FALSE(summary.grid);
  EXPECT_TRUE(summary.graph.edges.empty());
  EXPECT_TRUE(summary.blocks.blocks.empty());
}

TEST(GlobalSettlement, RegionalSurveyRecoversWithinOriginalCell) {
  auto plan = planSettlements();
  Request r{};
  r.config = plan.local(9379624469900299382ULL);
  r.layers = Neighborhoods | Buildings;
  auto result = generate(r);
  ASSERT_TRUE(result.site.chosen);
  EXPECT_GT(result.site.candidates.size(), 49u);
  auto chosen = result.site.candidates[*result.site.chosen];
  EXPECT_LT(
      planet::arcDistance(chosen.up, r.config.anchor, r.config.world.radius),
      10000.);
  EXPECT_EQ(planet::locate(chosen.up, plan.config.level),
            planet::locate(r.config.anchor, plan.config.level));
  EXPECT_FALSE(result.buildings.empty());
  EXPECT_FALSE(result.blocks.blocks.empty());
}
} // namespace
} // namespace omg::city
