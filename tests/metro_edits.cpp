#include "engine/resources/resource_manager.hpp"
#include "game/runtime/metro_geometry.hpp"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <stdexcept>
#include <sys/stat.h>

namespace omg::city::metro {
namespace {
namespace fs = std::filesystem;
class MetroEdits : public testing::Test {
protected:
  fs::path journal;
  void SetUp() override {
    auto path = (fs::temp_directory_path() / "omg-metro-edits-XXXXXX").string();
    ASSERT_TRUE(mkdtemp(path.data()));
    journal = fs::path(path) / "edits";
  }
  void TearDown() override {
    if (!journal.empty()) {
      std::error_code ec;
      fs::remove_all(journal.parent_path(), ec);
      EXPECT_FALSE(ec);
    }
  }
  static const GlobalPlan &source() {
    static const auto world = planSettlements(
        GlobalConfig{.world = {}, .level = 2, .population = 750000});
    return world;
  }
  static const Plan &city() {
    static const auto p =
        plan(source(), source().centers.front().id, {14., 20., 60.});
    return p;
  }
  std::string bytes() const {
    std::ifstream in(journal, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
  }
};
constexpr unsigned color = 0xfe01ab;
constexpr auto paint = glm::vec3(254, 1, 171) / 255.f;

struct Detail {
  unsigned painted{}, indices{};
  bool operator==(const Detail &) const = default;
};
Detail overview(const CityModel &model, unsigned cell) {
  for (auto &chunk : model.overview)
    for (auto &section : chunk.sections)
      if (section.cell == cell) {
        Detail detail{0, section.count};
        for (auto j = section.first; j < section.first + section.count; ++j) {
          auto &v = chunk.mesh.vertices.at(chunk.mesh.indices.at(j));
          detail.painted += v.albedo == paint;
        }
        return detail;
      }
  throw std::logic_error("missing metropolitan section");
}

TEST(MetroGeometry, DistantTowersKeepTheirDistrictRoofOnTheCurvedSurface) {
  CityModel model(plan(study("xiangzhou")), {}, false);
  auto &p = model.plan;
  unsigned landmarks = 0, rows = 0;
  for (auto &chunk : model.overview)
    for (auto &section : chunk.sections) {
      auto cell = section.cell;
      if (!p.cells[cell].urban())
        continue;
      auto page = generate(p, cell);
      unsigned index = 0;
      for (auto &block : p.blocksOf(cell)) {
        if (!block.buildings)
          continue;
        double footprint = 0.;
        for (unsigned side = 0; side < 2; ++side) {
          auto &r = block.rows[side];
          auto count = block.lots[side];
          ASSERT_GT(count, 0u);
          double sum = 0., peak = 0., area = 0.;
          for (unsigned n = 0; n < count; ++n) {
            auto &lot = page.lots.at(index++);
            ASSERT_EQ(&block, &p.blocks.at(lot.block));
            auto &b = lot.building;
            sum += b.height;
            peak = std::max(peak, b.height);
            auto &q = b.footprint;
            area += glm::distance(q[0], q[1]) * glm::distance(q[1], q[2]);
            if (b.height < 125.)
              continue;
            ++landmarks;
            Mesh proxy;
            appendBuildingProxy(proxy, b, false);
            // A rounded height alone cannot identify a stepped roof.
            // All of its tier corners should survive the page eviction.
            for (auto &v : proxy.vertices) {
              auto target =
                  glm::vec3(project(p, Point(v.position), v.position.z));
              bool found = false;
              for (unsigned j = section.first;
                   j < section.first + section.count; ++j) {
                auto &actual = chunk.mesh.vertices.at(chunk.mesh.indices.at(j));
                if (actual.position == target && actual.albedo == v.albedo) {
                  found = true;
                  break;
                }
              }
              ASSERT_TRUE(found) << lot.id;
            }
          }
          ASSERT_NEAR(r.meanHeight, sum / count, .0001);
          ASSERT_NEAR(r.peakHeight, peak, .0001);
          ASSERT_NEAR(r.footprint, area, .01);
          footprint += area;
          auto q = rowOutline(p, block, side);
          EXPECT_GT(p.area(q), 0.);
          EXPECT_LT(p.area(q), .5 * block.area);
          ++rows;
        }
        ASSERT_NEAR(footprint, block.coverage * block.area, .01);
      }
      ASSERT_EQ(index, page.lots.size());
    }
  EXPECT_GT(rows, 1000u);
  EXPECT_GT(landmarks, 0u);
}

TEST_F(MetroEdits, OverviewAndFinerMeshesAgreeAfterUnload) {
  auto &p = city();
  auto page = generate(p, p.core);
  ASSERT_GE(page.lots.size(), 2u);
  auto &a = page.lots[0], &b = page.lots[1];
  ASSERT_EQ(a.block, b.block);
  auto changes = readChanges(journal, p.id);
  appendChange(journal, changes, a.id, {false, color});
  Detail painted = overview(CityModel(p, journal, false), p.core);
  ASSERT_GT(painted.painted, 0u);

  // The first edit switches the entire block to proxies. Each subsequent
  // demolition must remove precisely its own indices, including the roof.
  auto proxyIndices = [&](const Lot &lot) {
    Mesh m;
    appendBuildingProxy(m, lot.building, false);
    return m.indices.size();
  };
  appendChange(journal, changes, b.id, {true, 0});
  const auto both = overview(CityModel(p, journal, false), p.core);
  EXPECT_EQ(painted.painted, both.painted);
  EXPECT_EQ(painted.indices - both.indices, proxyIndices(b));
  {
    CityModel model(p, journal, false);
    ASSERT_EQ(overview(model, p.core), both);
    for (auto lod : {Lod::District, Lod::Neighborhood, Lod::Building}) {
      auto mesh = geometry(model, {p.core, lod, a.building.entrance});
      EXPECT_EQ(mesh.facades + mesh.proxies, page.lots.size() - 1);
      if (lod == Lod::Building) {
        EXPECT_GT(mesh.facades, 0u);
      }
      EXPECT_TRUE(
          std::ranges::contains(mesh.mesh.vertices, paint, &Vertex::albedo));
    }
    EXPECT_EQ(overview(model, p.core), both);
    // Generated statistics are immutable even when geometry has been removed.
    EXPECT_EQ(model.plan.totals.buildings, p.totals.buildings);
  }

  appendChange(journal, changes, a.id, {true, 0});
  auto removed = overview(CityModel(p, journal, false), p.core);
  EXPECT_EQ(removed.painted, 0u);
  EXPECT_EQ(both.indices - removed.indices, proxyIndices(a));
}

TEST_F(MetroEdits, MissingParcelStopsPublicationAndRestoringTheSourceRetries) {
  const auto &p = city();
  auto expanded = plan(source(), p.place.id, {18., 27., 90., 2});
  ASSERT_EQ(expanded.id, p.id);
  ASSERT_NE(expanded.revision, p.revision);
  auto baseline = generate(p, p.core);
  auto next = generate(expanded, expanded.core);
  auto gone = std::ranges::find_if_not(baseline.lots, [&](const Lot &lot) {
    return std::ranges::contains(next.lots, lot.id, &Lot::id);
  });
  ASSERT_NE(gone, baseline.lots.end());
  auto changes = readChanges(journal, p.id);
  appendChange(journal, changes, gone->id, {false, color});
  auto original = bytes();
  ASSERT_FALSE(original.empty());

  // Resolving conflicts belongs to opening the complete model. A single
  // page may not know that another cell has lost a parcel.
  EXPECT_NO_THROW(generate(expanded, expanded.core, changes));
  EXPECT_THROW(affectedBlocks(expanded, changes), std::invalid_argument);
  TaskSystem workers(1);
  ResourceManager catalog(workers);
  auto load = [&](const Plan &current) {
    return catalog.request<CityModel>(
        ResourceType::mesh, "metro",
        [current, path = journal] { return CityModel(current, path, false); });
  };
  auto invalid = load(expanded);
  try {
    catalog.wait(invalid);
    FAIL() << "expected a conflicting parcel ID";
  } catch (const std::invalid_argument &e) {
    EXPECT_NE(std::string(e.what()).find(std::to_string(gone->id)),
              std::string::npos);
  }
  EXPECT_EQ(catalog.state(invalid), ResourceState::failed);
  EXPECT_FALSE(catalog.get(invalid));
  EXPECT_TRUE(catalog.release(invalid));
  EXPECT_EQ(bytes(), original);
  auto restored = load(p);
  workers.shutdown();
  EXPECT_NO_THROW(catalog.wait(restored));
  auto model = catalog.get(restored);
  ASSERT_TRUE(model);
  EXPECT_EQ(model->changes, changes);
  EXPECT_GT(overview(*model, p.core).painted, 0u);
  EXPECT_EQ(catalog.state(invalid), ResourceState::unloaded);
  EXPECT_TRUE(catalog.release(restored));
  EXPECT_EQ(bytes(), original);
}

TEST_F(MetroEdits, OnlyRegularFilesCanBeJournals) {
  ASSERT_EQ(::mkfifo(journal.c_str(), 0600), 0);
  EXPECT_THROW(readChanges(journal, 1), std::runtime_error);
  Changes changes{1, 0, {}};
  EXPECT_THROW(appendChange(journal, changes, 2, {true, 0}), std::runtime_error);
  EXPECT_TRUE(fs::is_fifo(journal));
  EXPECT_EQ(changes.revision, 0u);
}

TEST_F(MetroEdits, RejectsCompleteCorruptRecordsAndPreservesPartialTail) {
  const auto &p = city();
  auto changes = readChanges(journal, p.id);
  auto id = generate(p, p.core).lots.at(0).id;
  appendChange(journal, changes, id, {false, color});
  std::ofstream(journal, std::ios::app) << "CITY1 " << p.id << " 2 " << id;
  auto partial = bytes();
  EXPECT_EQ(CityModel(p, journal, false).changes, changes);
  EXPECT_EQ(bytes(), partial);
  std::ofstream(journal, std::ios::app) << " 1 0 0\n";
  auto corrupt = bytes();
  EXPECT_THROW(CityModel(p, journal, false), std::runtime_error);
  EXPECT_EQ(bytes(), corrupt);
}
} // namespace
} // namespace omg::city::metro
