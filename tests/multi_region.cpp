#include "engine/planet/coordinates.hpp"
#include "engine/settlement/regional_stream.hpp"
#include <algorithm>
#include <barrier>
#include <gtest/gtest.h>
#include <set>

namespace omg::city {
namespace {
TEST(MultiRegion, FullPlanetConservesPopulationAndSeparatesSettlementCaps) {
  auto p = planSettlements();
  std::set<Id> inhabited, cities, faces, connected;
  std::vector<Id> count(p.regions.size());
  for (auto &edge : p.transport.corridors) {
    connected.insert(edge.a);
    connected.insert(edge.b);
  }
  unsigned recovered = 0, farmland = 0, separate = 0, moved = 0;
  Id total = 0;
  for (unsigned i = 0; i < p.places.size(); ++i) {
    auto &a = p.places[i];
    auto &s = p.survey[a.region];
    auto &r = p.regions[a.region];
    EXPECT_TRUE(r.excluded.empty());
    EXPECT_GT(s.landmass, 0u);
    EXPECT_TRUE(s.usableMask & (1u << s.anchor));
    EXPECT_EQ(planet::locate(a.up, p.config.level), r.tile);
    EXPECT_LT(planet::sample(p.config.world, a.up).water, .5);
    EXPECT_GT(a.radius, 0);
    EXPECT_GE(a.capacity, a.residents);
    count[a.region] += a.residents;
    total += a.residents;
    inhabited.insert(s.landmass);
    if (a.type <= SettlementType::SmallCity)
      cities.insert(s.landmass);
    if (a.residents >= 1000000) {
      EXPECT_TRUE(connected.contains(a.region));
    }
    if (a.type == SettlementType::Farmstead &&
        planet::arcDistance(a.up, r.up, p.config.world.radius) > 5000)
      ++separate;
    for (unsigned j = 0; j < i; ++j) {
      auto &b = p.places[j];
      if (glm::distance(a.up, b.up) * p.config.world.radius <=
          a.radius + b.radius) {
        EXPECT_GT(planet::arcDistance(a.up, b.up, p.config.world.radius),
                  a.radius + b.radius);
      }
    }
  }
  for (unsigned i = 0; i < p.regions.size(); ++i) {
    auto &r = p.regions[i];
    auto &s = p.survey[i];
    auto &l = p.land[i];
    faces.insert(r.tile.face);
    EXPECT_EQ(p.progress[i].id, r.id);
    EXPECT_EQ(p.progress[i].stage, Stage::Settlement);
    EXPECT_EQ(p.progress[i].state, Progress::Complete);
    EXPECT_EQ(s.samples, 25u);
    EXPECT_EQ(p.reason[i].empty(), bool(count[i]));
    EXPECT_LE(count[i], r.capacity);
    EXPECT_LE(l.urban + l.rural + l.farmland, s.buildableArea + 1.e-5);
    recovered += s.recovered && count[i];
    moved += count[i] && !s.recovered && s.anchor != 12;
    if (!count[i] && l.farmland > 0) {
      ++farmland;
      EXPECT_TRUE(connected.contains(i));
      EXPECT_EQ(l.urban, 0.);
      EXPECT_GT(p.landscape(i).region->farming.share, 0.);
    }
  }
  EXPECT_EQ(total, p.config.population);
  EXPECT_EQ(faces.size(), 6u);
  EXPECT_GT(inhabited.size(), 2u);
  EXPECT_GT(cities.size(), 1u);
  EXPECT_GT(moved, 50u);
  EXPECT_GT(recovered, 0u);
  EXPECT_GT(farmland, 0u);
  EXPECT_GT(separate, 0u);
}
TEST(MultiRegion, ReplacingOneSurveyDoesNotBlendTheNeighborsTwice) {
  GlobalConfig config;
  config.world.seed = 42; // includes an inaccessible high-capacity coast
  auto plan = planSettlements(config);
  auto raw = plan.regions;
  auto i = plan.centers.front().region;
  raw[i] = surveyRegion(*plan.climate, i, plan.survey[i]);
  classifySurvey(raw[i], plan.survey[i]);
  finishSurvey(*plan.climate, raw, plan.survey);
  for (unsigned j = 0; j < raw.size(); ++j) {
    EXPECT_EQ(plan.regions[j].capacity, raw[j].capacity);
    EXPECT_EQ(plan.regions[j].culture, raw[j].culture);
    EXPECT_EQ(plan.regions[j].morphology, raw[j].morphology);
    EXPECT_EQ(plan.regions[j].roads, raw[j].roads);
  }
}
TEST(MultiRegion, SparseWorldBoundsAgricultureAndHonorsTheActualFoundation) {
  for (Id budget : {1, 499, 500, 501, 50000, 90000}) {
    auto p = planSettlements({{}, 3, budget});
    double area = 0.;
    unsigned external = 0;
    for (unsigned i = 0; i < p.land.size(); ++i) {
      auto &l = p.land[i];
      if (l.farmland && !std::ranges::contains(p.centers, i, &Center::region)) {
        EXPECT_GT(l.transport, 0.);
        ++external;
      }
      area += l.farmland;
    }
    EXPECT_LE(area, 80000. * budget + .01);
    EXPECT_LE(external + p.centers.size(), std::max<Id>(1, budget / 500));
  }
  GlobalConfig c;
  c.world.seed = 42;
  auto p = planSettlements(c);
  for (auto &hub : p.centers) {
    auto &s = p.survey[hub.region];
    EXPECT_TRUE(s.usableMask & (1u << s.anchor));
    if (hub.population >= 1000000) {
      EXPECT_GT(p.land[hub.region].transport, 0.);
    }
  }
}
TEST(MultiRegion, NestedPlanningAndMalformedQueueSizes) {
  TaskSystem owner(1);
  std::array<RegionProgress, 2> states{};
  GenerationQueue queue(states, {});
  owner
      .submit([&] {
        queue.run(Stage::Land, 0, [](unsigned) {
          std::this_thread::sleep_for(std::chrono::milliseconds(2));
        });
        auto p = planSettlements({{}, 1});
        EXPECT_FALSE(p.regions.empty());
      })
      .get();
  EXPECT_EQ(states[1].state, Progress::Complete);
  GlobalPlan p;
  p.regions.resize(1);
  EXPECT_THROW(connectRegions({}, p.regions, {}, {}, &queue),
               std::invalid_argument);
  EXPECT_THROW(populate(p, queue), std::invalid_argument);
}
TEST(MultiRegion, PriorityAndWorkerOrderCannotAffectPlanning) {
  GlobalConfig c;
  c.level = 3;
  Scheduling serial, reverse;
  serial.workers = 1;
  for (unsigned i = 0; i < 384; ++i)
    reverse.priorities[i] = int(i);
  auto a = planSettlements(c, serial), b = planSettlements(c, reverse);
  ASSERT_EQ(a.id, b.id);
  ASSERT_EQ(a.peakActive, 1u);
  ASSERT_EQ(a.places.size(), b.places.size());
  ASSERT_EQ(a.transport.corridors.size(), b.transport.corridors.size());
  for (unsigned i = 0; i < a.regions.size(); ++i) {
    EXPECT_EQ(a.survey[i].landmass, b.survey[i].landmass);
    EXPECT_EQ(a.regions[i].up, b.regions[i].up);
    EXPECT_EQ(a.land[i].farmland, b.land[i].farmland);
    EXPECT_EQ(a.reason[i], b.reason[i]);
  }
  for (unsigned i = 0; i < a.places.size(); ++i) {
    auto &x = a.places[i], &y = b.places[i];
    EXPECT_EQ(x.id, y.id);
    EXPECT_EQ(x.up, y.up);
    EXPECT_EQ(x.parent, y.parent);
    EXPECT_EQ(x.residents, y.residents);
    EXPECT_EQ(x.radius, y.radius);
  }
  for (unsigned i = 0; i < a.transport.corridors.size(); ++i) {
    EXPECT_EQ(a.transport.corridors[i].id, b.transport.corridors[i].id);
    EXPECT_EQ(a.transport.corridors[i].cost, b.transport.corridors[i].cost);
  }
  std::stop_source source;
  source.request_stop();
  auto i = a.centers.front().region;
  reverse.cancellation[i] = source.get_token();
  auto partial = planSettlements(c, reverse);
  EXPECT_NE(partial.id, a.id);
  EXPECT_EQ(partial.progress[i].state, Progress::Cancelled);
  EXPECT_EQ(partial.reason[i], "cancelled");
  EXPECT_EQ(partial.land[i].reserve, partial.regions[i].features.area);
  EXPECT_EQ(std::ranges::count(partial.progress, Progress::Complete,
                               &RegionProgress::state),
            383);
  EXPECT_FALSE(std::ranges::contains(partial.centers, i, &Center::region));
  EXPECT_FALSE(partial.centers.empty());
  TaskSystem pool(2);
  ResourceManager catalog(pool);
  auto snapshot = std::make_shared<const GlobalPlan>(std::move(partial));
  RegionalStream stream(catalog, snapshot);
  stream.request(i, 10000.);
  EXPECT_EQ(stream.wait().detail(), Detail::Regional);
  EXPECT_THROW(stream.request(i, 0.), std::invalid_argument);
}
TEST(MultiRegion, FailedWorkIsIsolatedAndResumeOnlyReplaysMissingDependencies) {
  std::array<RegionProgress, 4> states{};
  Scheduling scheduling;
  scheduling.workers = 2;
  std::stop_source stop;
  scheduling.cancellation[2] = stop.get_token();
  stop.request_stop();
  GenerationQueue queue(states, scheduling);
  std::barrier gate(2);
  std::array<unsigned, 4> runs{};
  queue.run(Stage::Scan, 0, [&](unsigned i) {
    if (++runs[i] == 1 && i < 2)
      gate.arrive_and_wait();
    if (i == 0 || (i == 3 && runs[i] == 1))
      throw std::runtime_error("fault");
  });
  EXPECT_EQ(queue.peakActive(), 2u);
  EXPECT_EQ(states[0].state, Progress::Failed);
  EXPECT_EQ(states[0].error, "fault");
  EXPECT_EQ(states[2].state, Progress::Cancelled);
  EXPECT_EQ(states[3].retries, 1u);
  EXPECT_EQ(states[3].state, Progress::Complete);
  std::array<unsigned, 4> done{};
  auto classify = [&] {
    queue.run(Stage::Classification, dependency(Stage::Scan),
              [&](unsigned i) { ++done[i]; });
  };
  classify();
  EXPECT_EQ(done, (std::array<unsigned, 4>{0, 1, 0, 1}));
  queue.resume(0);
  queue.resume(2);
  classify();
  EXPECT_EQ(states[2].state, Progress::Waiting);
  queue.run(Stage::Scan, 0, [&](unsigned i) { ++runs[i]; });
  classify();
  EXPECT_EQ(done, (std::array<unsigned, 4>{1, 1, 1, 1}));
  EXPECT_EQ(runs, (std::array<unsigned, 4>{3, 1, 1, 2}));
}
TEST(MultiRegion, ConcurrentDetailsSurviveOtherFailureAndEviction) {
  auto plan = std::make_shared<const GlobalPlan>(planSettlements());
  TaskSystem workers(3);
  ResourceManager catalog(workers);
  RegionalSet set(catalog, plan);
  std::vector<Target> targets;
  for (unsigned i : {13u, 375u, 390u}) {
    Request r{};
    auto hub = std::ranges::find(plan->centers, i, &Center::region);
    r.config =
        hub == plan->centers.end() ? plan->landscape(i) : plan->local(hub->id);
    r.layers = Streets | Lots | Buildings;
    r.deferPavement = true;
    targets.push_back({i, 10, r});
  }
  targets.back().local->edits.revision = 123;
  targets.back().local->edits.base = 12;
  for (unsigned i = 1; i <= 7; ++i)
    targets.push_back({i, 0, {}});
  auto drain = [&] {
    set.update(targets);
    while (!set.poll())
      std::this_thread::yield();
  };
  drain();
  EXPECT_EQ(set.size(), RegionalSet::capacity);
  auto a = set.view(13).local;
  ASSERT_TRUE(a);
  ASSERT_TRUE(set.view(375).local);
  EXPECT_FALSE(a->buildings.empty());
  EXPECT_NE(a->site.layout.id, set.view(375).local->site.layout.id);
  EXPECT_EQ(set.status()[390].state, Progress::Failed);
  EXPECT_EQ(set.status()[390].attempts, 2u);
  EXPECT_EQ(targets[2].local->edits.base, 12u);
  targets[2].local->edits = {};
  targets[2].local->block = Id{999};
  drain();
  EXPECT_EQ(set.status()[390].state, Progress::Failed);
  EXPECT_EQ(set.status()[390].attempts, 2u);
  EXPECT_EQ(a, set.view(13).local);
  targets[2].local->block.reset();
  drain();
  EXPECT_EQ(a, set.view(13).local);
  auto farm = set.view(390).local;
  ASSERT_TRUE(farm);
  EXPECT_TRUE(farm->buildings.empty());
  EXPECT_FALSE(farm->fields.empty());
  auto parcel = a->buildings.front().parcel;
  auto &edits = targets[0].local->edits;
  edits.base = targets[0].local->config.key();
  edits.revision = 1;
  edits.parcels[parcel] = {true, 0};
  set.update({});
  EXPECT_EQ(set.status()[13].state, Progress::Cancelled);
  EXPECT_EQ(set.view(13).detail(), Detail::Global);
  std::ranges::reverse(targets);
  drain();
  auto edited = set.view(13).local;
  ASSERT_TRUE(edited);
  EXPECT_EQ(a->site.layout.id, edited->site.layout.id);
  EXPECT_EQ(edited->buildings.size() + 1, a->buildings.size());
  EXPECT_FALSE(
      std::ranges::contains(edited->buildings, parcel, &Building::parcel));
  EXPECT_EQ(farm->fields.front().id, set.view(390).local->fields.front().id);
}
} // namespace
} // namespace omg::city
