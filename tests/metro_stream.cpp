#include "engine/settlement/metro/stream.hpp"
#include <algorithm>
#include <barrier>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <gtest/gtest.h>
#include <map>
#include <set>
#include <stdexcept>

namespace omg::city::metro {
namespace {
namespace fs = std::filesystem;

TEST(MetroStream, ReversingUsesTheSameComplementaryWeights) {
  Transition fade;
  auto share = [&](Id key) {
    if (fade.current == key)
      return fade.weight();
    return fade.previous == key ? 1.f - fade.weight() : 0.f;
  };
  auto advance = [&](double seconds, Id desired) {
    auto before = share(12);
    fade.advance(seconds, desired);
    auto after = share(12);
    // Even a stalled frame cannot skip the whole transition.
    EXPECT_LT(std::abs(after - before), .17f);
    EXPECT_GE(after, 0.f);
    EXPECT_LE(after, 1.f);
    EXPECT_FLOAT_EQ(share(12) + share(31), 1.f);
    return after - before;
  };
  fade.begin(12);
  for (int i = 0; i < 32; ++i)
    fade.advance(.02, 12);
  ASSERT_FALSE(fade.active());
  fade.begin(31);
  EXPECT_EQ(share(12), 1.f);
  EXPECT_THROW(fade.begin(8), std::logic_error);
  EXPECT_THROW(fade.advance(-.1, 31), std::invalid_argument);
  EXPECT_THROW(fade.advance(NAN, 31), std::invalid_argument);
  EXPECT_EQ(advance(0., 31), 0.f);
  for (int i = 0; i < 10; ++i)
    EXPECT_LT(advance(.02, 31), 0.f);
  auto halfway = share(12);
  EXPECT_GT(halfway, .2f);
  EXPECT_LT(halfway, .8f);
  for (int i = 0; i < 4; ++i)
    EXPECT_GT(advance(.02, 12), 0.f);
  for (int i = 0; i < 4; ++i)
    EXPECT_LT(advance(.02, 31), 0.f);
  EXPECT_FLOAT_EQ(share(12), halfway);
  for (int i = 0; i < 12; ++i)
    EXPECT_GE(advance(2., 12), 0.f);
  ASSERT_FALSE(fade.active());
  EXPECT_EQ(fade.current, 12u);
  fade.begin(0); // Eviction can be cancelled while the overview takes over.
  fade.advance(.03, 0);
  EXPECT_GT(share(0), 0.f);
  fade.advance(.04, 12);
  EXPECT_FALSE(fade.active());
  EXPECT_EQ(share(12), 1.f);
}

const GlobalPlan &world() {
  static const auto g = [] {
    GlobalConfig c;
    c.level = 2;
    c.world.seed = 74821;
    c.population = 750000;
    return planSettlements(c);
  }();
  return g;
}
const Plan &sampleCity() {
  static const auto p =
      plan(world(), world().centers.at(0).id, {14., 20., 60.});
  return p;
}

TEST(MetroStream, RefinedFacadeSurveyInvalidatesPagesAtTheSameBudget) {
  auto &p = sampleCity();
  auto g = world();
  for (auto &policy : g.policies)
    policy.architecture.timber = .123456;
  auto revised = plan(g, p.place.id, p.budget);
  ASSERT_EQ(p.id, revised.id);
  ASSERT_EQ(p.source, revised.source);
  ASSERT_EQ(p.blocks.size(), revised.blocks.size());
  ASSERT_NE(p.fabric.front().architecture.timber,
            revised.fabric.front().architecture.timber);
  EXPECT_NE(p.revision, revised.revision);
  SpatialIndex old(p);
  auto q = p.cells[p.core].center;
  EXPECT_THROW(old.locate(revised, q), std::invalid_argument);
  auto selection = old.select(p, q, 1.);
  ASSERT_FALSE(selection.empty());
  EXPECT_NE(pageKey(p, selection.front(), 0),
            pageKey(revised, selection.front(), 0));
}

TEST(MetroStream, BothSidesOfAnActualDistrictLineStayResident) {
  auto &p = sampleCity();
  SpatialIndex index(p);
  auto district = p.cells[p.core].district;
  unsigned crossings = 0;
  for (auto i : p.districts.at(district).cells) {
    auto &a = p.cells[i];
    for (unsigned edge = 0; edge < 4; ++edge) {
      auto j = p.neighbor(i, edge);
      if (j == none || !p.cells[j].urban() || p.cells[j].district == district)
        continue;
      auto &b = p.cells[j];
      SCOPED_TRACE(a.id);
      ++crossings;
      // Style influence spills across the line in both directions.
      auto inside = p.fabric.at(a.fabric).core;
      auto outside = p.fabric.at(b.fabric).core;
      EXPECT_GT(outside, 0.);
      EXPECT_LT(inside, 1.);
      EXPECT_LT(std::abs(inside - outside), .5);
      EXPECT_LT(std::abs(a.density - b.density), .25);

      auto from = a.corners[edge], to = a.corners[(edge + 1) % 4];
      auto q = (from + to) * .5;
      auto normal = glm::normalize(Point(from.y - to.y, to.x - from.x));
      EXPECT_NEAR(ground(a, q), ground(b, q), 1.e-7);
      for (auto k : {i, j})
        EXPECT_EQ(index.locate(p, p.cells[k].center), k);
      StreamBudget budget{4, 2, 800., 400., 80.};
      std::vector<Selection> previous;
      std::map<unsigned, Id> keys;
      for (int step = 0; step < 10; ++step) {
        auto eye = q + normal * (step % 2 ? -.2 : .2);
        EXPECT_EQ(index.locate(p, eye), step % 2 ? j : i);
        auto next = index.select(p, eye, 1.8, budget, previous);
        EXPECT_LE(next.size(), budget.pages);
        ASSERT_EQ(std::ranges::count(next, Lod::Building, &Selection::lod), 2);
        std::set<unsigned> unique;
        for (auto &s : next) {
          EXPECT_TRUE(unique.insert(s.cell).second);
          if (s.lod != Lod::Building)
            continue;
          auto key = pageKey(p, s, 0);
          EXPECT_NE(key, 0u);
          EXPECT_EQ(keys.emplace(s.cell, key).first->second, key);
        }
        ASSERT_TRUE(keys.contains(i) && keys.contains(j));
        EXPECT_NE(keys.at(i), keys.at(j));
        EXPECT_EQ(keys.size(), 2u);
        previous = std::move(next);
      }
    }
  }
  EXPECT_GT(crossings, 1u);
}

TEST(MetroStream, RetainedRiverMarginsYieldToCloserHomesAndFields) {
  auto p = sampleCity();
  auto i = p.core, j = p.neighbor(i, 1);
  ASSERT_NE(j, none);
  p.streets.clear();
  auto &bank = p.cells[i];
  bank.pattern = Pattern::Natural;
  bank.terrain = GroundType::River;
  bank.canopy = 0.f;
  bank.vegetation = .6f;
  bank.frozenSoil = false;
  auto &f = p.region.features;
  f.temperature = 291.;
  f.elevation = bank.elevation;
  auto edge = .5 * (bank.corners[1] + bank.corners[2]);
  auto across = glm::normalize(p.cells[j].center - edge);
  StreamBudget budget{1, 1, 800., 400., 80.};
  for (auto pattern : {Pattern::Urban, Pattern::Farmland}) {
    p.cells[j].pattern = pattern;
    SpatialIndex index(p);
    EXPECT_FALSE(index.banks[j]);
    auto previous = index.select(p, edge - across, 2., budget);
    ASSERT_EQ(previous.size(), 1u);
    EXPECT_EQ(previous.front().cell, i);
    for (auto q : {edge, edge + .1 * across}) {
      auto closer = index.select(p, q, 2., budget, previous);
      ASSERT_EQ(closer.size(), 1u);
      EXPECT_EQ(closer.front().cell, j);
      EXPECT_EQ(closer.front().lod, Lod::Building);
    }
    auto far = index.select(p, edge, 470., budget, previous);
    EXPECT_FALSE(std::ranges::contains(far, i, &Selection::cell));
  }
  bank.frozenSoil = true;
  auto frozen = SpatialIndex(p).select(p, bank.center, 2., budget);
  EXPECT_FALSE(std::ranges::contains(frozen, i, &Selection::cell));
}

TEST(MetroStream, HysteresisRespectsBudgetAndRejectsStaleIndexes) {
  auto &p = sampleCity();
  SpatialIndex index(p);
  auto q = p.cells[p.core].center;
  StreamBudget budget{1, 1, 800., 400., 80.};
  auto near = index.select(p, q, 1., budget);
  ASSERT_EQ(near.size(), 1u);
  EXPECT_EQ(near[0].cell, p.core);
  EXPECT_EQ(near[0].lod, Lod::Building);
  auto focus = near.front().focus;
  auto drift = focus + Point{39., 0.};
  EXPECT_EQ(index.select(p, drift, 1., budget, near), near);
  EXPECT_NE(index.select(p, drift, 1., budget), near);
  auto moved = index.select(p, focus + Point{72., 0.}, 1., budget, near);
  ASSERT_EQ(moved.at(0).cell, p.core);
  EXPECT_NE(pageKey(p, moved.front(), 0), pageKey(p, near.front(), 0));
  auto retained = [&](double z) { return index.select(p, q, z, budget, near); };
  EXPECT_EQ(retained(84.), near);
  EXPECT_EQ(index.select(p, q, 84., budget).at(0).lod, Lod::Neighborhood);
  auto middle = retained(100.);
  ASSERT_EQ(middle.at(0).lod, Lod::Neighborhood);
  EXPECT_EQ(index.select(p, q, 412., budget, middle), middle);
  auto distant = retained(495.);
  ASSERT_EQ(distant.at(0).lod, Lod::District);
  EXPECT_EQ(index.select(p, q, 825., budget, distant), distant);
  EXPECT_TRUE(index.select(p, q, 825., budget).empty());
  EXPECT_TRUE(index.select(p, q, 920., budget, distant).empty());
  EXPECT_NE(pageKey(p, near[0], 0), pageKey(p, middle[0], 0));
  EXPECT_NE(pageKey(p, middle[0], 0), pageKey(p, distant[0], 0));
  budget.facades = 0;
  EXPECT_EQ(retained(1.), middle);
  budget.pages = 0;
  EXPECT_TRUE(retained(1.).empty());
  budget.neighborhoodRadius = 5000.;
  EXPECT_THROW(retained(1.), std::invalid_argument);
  EXPECT_THROW(index.select(p, q, -1.), std::invalid_argument);
  EXPECT_THROW(index.select(p, Point{NAN, 0.}, 0.), std::invalid_argument);
  EXPECT_THROW(index.locate(p, Point{0., INFINITY}), std::invalid_argument);
  EXPECT_EQ(index.locate(p, Point{1.e8, 0.}), none);
  EXPECT_THROW(generate(p, none), std::out_of_range);

  auto expanded = plan(world(), p.place.id, {18., 27., 90., 2});
  ASSERT_EQ(expanded.id, p.id);
  ASSERT_NE(expanded.revision, p.revision);
  EXPECT_GT(expanded.side, p.side);
  EXPECT_GT(expanded.centers.size(), p.centers.size());
  EXPECT_THROW(index.select(expanded, q, 1.), std::invalid_argument);
  EXPECT_THROW(index.locate(expanded, q), std::invalid_argument);
  auto next = SpatialIndex(expanded).select(expanded, q, 1.);
  ASSERT_FALSE(next.empty());
  EXPECT_EQ(expanded.cells[next.front().cell].id, p.cells[p.core].id);
  EXPECT_NE(pageKey(expanded, next.front(), 0), pageKey(p, near[0], 0));
}

// Compare deterministic outputs directly. Generation timings and C++ object
// padding are not part of a page's identity.
void samePage(const Page &a, const Page &b) {
  SCOPED_TRACE(a.id);
  ASSERT_EQ(a.id, b.id);
  ASSERT_EQ(a.cell, b.cell);
  ASSERT_EQ(a.lots.size(), b.lots.size());
  for (unsigned j = 0; j < a.lots.size(); ++j) {
    auto &x = a.lots[j], &y = b.lots[j];
    ASSERT_EQ(x.id, y.id);
    ASSERT_EQ(x.block, y.block);
    ASSERT_EQ(x.street, y.street);
    ASSERT_EQ(x.boundary, y.boundary);
    ASSERT_EQ(x.access, y.access);
    auto &u = x.building, &v = y.building;
    ASSERT_EQ(u.id, v.id);
    ASSERT_EQ(u.designSeed, v.designSeed);
    ASSERT_TRUE(u.designSeed);
    ASSERT_EQ(u.designKey(), *u.designSeed);
    ASSERT_EQ(u.parcel, v.parcel);
    ASSERT_EQ(u.footprint, v.footprint);
    ASSERT_EQ(u.entrance, v.entrance);
    ASSERT_EQ(u.serviceBay, v.serviceBay);
    ASSERT_EQ(u.facade, v.facade);
    ASSERT_EQ(u.base, v.base);
    ASSERT_EQ(u.height, v.height);
    ASSERT_EQ(u.floors, v.floors);
    ASSERT_EQ(u.use, v.use);
    ASSERT_EQ(u.roof, v.roof);
  }
}

TEST(MetroStream, AWholeDistrictRebuildsInReverseAndConcurrently) {
  const auto &p = sampleCity();
  auto &district = p.districts.at(p.cells[p.core].district);
  auto &cells = district.cells;
  ASSERT_GT(cells.size(), 1u);
  struct Detail {
    Page page;
    Mesh mesh;
  };
  auto build = [&](bool reverse) {
    std::map<unsigned, Detail> result;
    for (size_t k = 0; k < cells.size(); ++k) {
      auto i = cells[reverse ? cells.size() - 1 - k : k];
      auto &d = result[i];
      d.page = generate(p, i);
      if (!d.page.lots.empty())
        d.mesh = buildingMesh(d.page.lots[0].building, true);
    }
    return result;
  };
  auto reference = build(false);
  std::barrier start(2);
  auto worker = std::async(std::launch::async, [&] {
    start.arrive_and_wait();
    return build(true);
  });
  start.arrive_and_wait();
  auto second = build(false);
  auto reversed = worker.get();
  std::set<Id> ids;
  unsigned triangles = 0;
  for (auto &[i, expected] : reference) {
    ASSERT_EQ(expected.page.id, p.cells.at(i).id);
    for (auto &lot : expected.page.lots) {
      ASSERT_TRUE(ids.insert(lot.id).second);
      ASSERT_TRUE(ids.insert(lot.building.id).second);
    }
    triangles += expected.mesh.indices.size() / 3;
    for (auto other : {&second.at(i), &reversed.at(i)}) {
      ASSERT_NO_FATAL_FAILURE(samePage(expected.page, other->page));
      EXPECT_EQ(expected.mesh.indices, other->mesh.indices);
      EXPECT_TRUE(std::ranges::equal(
          expected.mesh.vertices, other->mesh.vertices,
          [](const Vertex &a, const Vertex &b) {
            return a.position == b.position && a.normal == b.normal &&
                   a.albedo == b.albedo && a.uv == b.uv &&
                   a.metalRough == b.metalRough && a.tangent == b.tangent;
          }));
    }
  }
  EXPECT_EQ(ids.size(), 2 * district.totals.buildings);
  EXPECT_GT(triangles, 0u);
}

TEST(MetroStream, ChangesFollowParcelIdsAndInvalidateCachedGeometry) {
  const auto &p = sampleCity();
  auto baseline = generate(p, p.core);
  auto path = (fs::temp_directory_path() / "omg-metro-XXXXXX").string();
  ASSERT_TRUE(mkdtemp(path.data()));
  struct Directory {
    fs::path root;
    ~Directory() {
      std::error_code ignored;
      fs::remove_all(root, ignored);
    }
  } temp{path};
  auto file = temp.root / "changes";
  auto changes = readChanges(file, p.id);
  auto selection = Selection{p.core, Lod::Building};
  auto initial = pageKey(p, selection, editId(changes));
  // Expansion renumbers raster offsets. Edits must survive on the same land.
  const auto expanded = plan(world(), p.place.id, {18., 27., 90., 2});
  auto updated = generate(expanded, expanded.core);
  ASSERT_EQ(updated.id, baseline.id);
  ASSERT_NE(updated.cell, baseline.cell);
  std::vector<Id> retained;
  for (auto &lot : baseline.lots) {
    auto it = std::ranges::find(updated.lots, lot.id, &Lot::id);
    if (it != updated.lots.end()) {
      for (unsigned j = 0; j < 4; ++j)
        EXPECT_LT(glm::distance(it->boundary[j], lot.boundary[j]), .002);
      EXPECT_EQ(it->building.id, lot.building.id);
      retained.push_back(lot.id);
    }
  }
  ASSERT_GE(retained.size(), 2u);
  auto remove = retained.front(), paint = retained.back();
  appendChange(file, changes, remove, {true, 0});
  auto first = pageKey(p, selection, editId(changes));
  EXPECT_NE(first, initial);
  appendChange(file, changes, paint, {false, 0x2488f0});
  auto saved = readChanges(file, p.id);
  EXPECT_EQ(changes, saved);
  for (auto *city : {&p, &expanded}) {
    auto page = generate(*city, city->core);
    std::set<unsigned> expected;
    for (auto &lot : page.lots)
      if (saved.parcels.contains(lot.id))
        expected.insert(lot.block);
    EXPECT_EQ(affectedBlocks(*city, saved),
              std::vector<unsigned>(expected.begin(), expected.end()));
  }
  EXPECT_NE(pageKey(p, selection, editId(saved)), first);
  auto other = saved;
  other.parcels[paint].rgb = 0;
  EXPECT_NE(editId(saved), editId(other));
  EXPECT_THROW(appendChange(file, other, paint, {true, 0}), std::runtime_error);
  EXPECT_THROW(readChanges(file, p.id + 1), std::runtime_error);
  other.base = p.id + 1;
  EXPECT_THROW(generate(p, p.core, other), std::invalid_argument);
  EXPECT_THROW(affectedBlocks(p, other), std::invalid_argument);
  EXPECT_EQ(readChanges(file, p.id), saved);

  auto edited = [&](Page page) {
    std::erase_if(page.lots, [&](auto &lot) { return lot.id == remove; });
    for (auto &lot : page.lots)
      if (lot.id == paint)
        lot.building.facade = glm::vec3(36, 136, 240) / 255.f;
    return page;
  };
  auto restored = plan(world(), p.place.id, p.budget);
  ASSERT_EQ(restored.id, p.id);
  ASSERT_EQ(restored.revision, p.revision);
  samePage(edited(baseline), generate(restored, restored.core, saved));
  samePage(edited(updated), generate(expanded, expanded.core, saved));
  samePage(baseline, generate(p, p.core));
}

TEST(MetroStream, SharedBlockPrefixesDoNotAliasEdits) {
  const auto &p = sampleCity();
  std::map<unsigned, Id> first;
  std::map<Id, unsigned> lots;
  Changes all{p.id, 1, {}};
  std::set<unsigned> blocks;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    if (!p.cells[i].totals.buildings)
      continue;
    for (const auto &lot : generate(p, i).lots) {
      ASSERT_TRUE(lots.emplace(lot.id, lot.block).second);
      auto bucket = unsigned(p.blocks[lot.block].id >> 56);
      ASSERT_EQ(lot.id >> 56, bucket);
      first.try_emplace(bucket, lot.id);
      all.parcels[lot.id] = {true, 0};
      blocks.insert(lot.block);
    }
  }
  ASSERT_GT(blocks.size(), first.size());
  Changes sparse{p.id, 1, {}};
  std::set<unsigned> targets;
  for (auto [bucket, id] : first) {
    if (bucket % 2 == 0) {
      sparse.parcels[id] = {false, 0x123456};
      targets.insert(lots.at(id));
    }
  }
  ASSERT_FALSE(targets.empty());
  EXPECT_EQ(affectedBlocks(p, sparse),
            std::vector<unsigned>(targets.begin(), targets.end()));
  EXPECT_EQ(affectedBlocks(p, all),
            std::vector<unsigned>(blocks.begin(), blocks.end()));
  Id missing = sparse.parcels.begin()->first ^ 1;
  ASSERT_FALSE(lots.contains(missing));
  sparse.parcels[missing] = {true, 0};
  EXPECT_THROW(affectedBlocks(p, sparse), std::invalid_argument);
}

TEST(MetroStream, EditedKeysRequireExactlyOneBuildableParcel) {
  const auto &p = sampleCity();
  EXPECT_TRUE(affectedBlocks(p, {}).empty());
  EXPECT_TRUE(affectedBlocks(p, {p.id, 0, {}}).empty());
  EXPECT_THROW(affectedBlocks(p, {p.id + 1, 0, {}}), std::invalid_argument);
  auto page = generate(p, p.core);
  ASSERT_GE(page.lots.size(), 3u);
  auto first = page.lots.front();
  auto last = page.lots.back();
  ASSERT_NE(first.block, last.block);
  Changes edited{p.id, 3, {}};
  edited.parcels[last.id] = {false, 0xffffff};
  edited.parcels[first.id] = {true, 0};
  ASSERT_EQ(page.lots[1].block, first.block);
  edited.parcels[page.lots[1].id] = {false, 0};
  EXPECT_EQ(affectedBlocks(p, edited),
            (std::vector<unsigned>{first.block, last.block}));

  auto invalid = edited;
  invalid.base = 0;
  EXPECT_THROW(affectedBlocks(p, invalid), std::invalid_argument);
  for (bool demolished : {false, true}) {
    invalid = edited;
    invalid.parcels[first.id] = {demolished, 0x1000000};
    EXPECT_THROW(affectedBlocks(p, invalid), std::invalid_argument);
    EXPECT_THROW(generate(p, p.core, invalid), std::invalid_argument);
  }

  edited.parcels.erase(last.id);
  auto broken = p;
  broken.blocks[last.block] = broken.blocks[first.block];
  EXPECT_THROW(affectedBlocks(broken, edited), std::invalid_argument);
  broken.blocks[last.block] = p.blocks[last.block];
  // The slot and block still exist but a changed subdivision, road reserve
  // or survey origin must not attach a demolition to a different footprint.
  ++broken.blocks[first.block].lots[0];
  EXPECT_THROW(affectedBlocks(broken, edited), std::invalid_argument);
  broken.blocks[first.block] = p.blocks[first.block];
  ++broken.blocks[first.block].halfWidth[0];
  EXPECT_THROW(affectedBlocks(broken, edited), std::invalid_argument);
  broken.blocks[first.block] = p.blocks[first.block];
  broken.frame.origin.x += 5.;
  EXPECT_THROW(affectedBlocks(broken, edited), std::invalid_argument);
  broken.frame = p.frame;
  broken.blocks[first.block].space = Space::Plaza;
  EXPECT_THROW(affectedBlocks(broken, edited), std::invalid_argument);
}
} // namespace
} // namespace omg::city::metro
