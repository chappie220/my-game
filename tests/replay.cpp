#include "engine/settlement/replay.hpp"
#include "engine/environment/world.hpp"
#include "engine/settlement/edits.hpp"
#include <fstream>
#include <future>
#include <gtest/gtest.h>
#include <unistd.h>
namespace omg::city {
namespace {
namespace fs = std::filesystem;
struct Replay : testing::Test {
  fs::path dir, path;
  GlobalConfig config;
  void SetUp() override {
    auto tmp = (fs::temp_directory_path() / "omg-recipe-XXXXXX").string();
    ASSERT_TRUE(mkdtemp(tmp.data()));
    dir = tmp;
    path = dir / "world";
    config.level = 2;
    config.world.id = UINT64_MAX;
    config.world.seed = 93264;
    config.world.radius = 6372123.125;
    config.population = 3642211;
    config.identities = {{31, Identity::North}, {12, Identity::Nanning}};
  }
  void TearDown() override {
    if (!dir.empty())
      fs::remove_all(dir);
  }
  std::string bytes(const fs::path &file) {
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), {}};
  }
};

TEST_F(Replay, ReservationCannotAliasTwoIdentityOverrides) {
  GlobalConfig a, b;
  a.level = b.level = 4;
  a.identities = {{885, Identity::Guangzhou}, {886, Identity::Zhuhai}};
  b.regionalPopulation = {{7, 10}};
  EXPECT_NE(planId(a), planId(b));
  EXPECT_NE(planId(a), planId(GlobalConfig{}));
  EXPECT_NE(planId(b), planId(GlobalConfig{}));
  // Adding the optional section must leave unreserved worlds unchanged.
  b.regionalPopulation.clear();
  EXPECT_EQ(planId(b), planId(GlobalConfig{}));
}

TEST_F(Replay, RestoresClimatePolicyAndSettlementIdentity) {
  auto source = planSettlements(config);
  saveRecipe(path, source);
  auto result = replay(path);
  EXPECT_EQ(source.id, result.id);
  EXPECT_EQ(result.config.world.key(), config.world.key());
  EXPECT_EQ(result.config.identities, config.identities);
  EXPECT_EQ(result.config.population, config.population);
  ASSERT_EQ(result.regions.size(), source.regions.size());
  ASSERT_EQ(result.centers.size(), source.centers.size());
  ASSERT_FALSE(result.centers.empty());
  EXPECT_EQ(result.climate->snapshot->hour(), 48u);
  for (unsigned i = 0; i < result.regions.size(); ++i) {
    EXPECT_EQ(source.climate->snapshot->grid()[i].air,
              result.climate->snapshot->grid()[i].air);
    EXPECT_EQ(source.regions[i].id, result.regions[i].id);
    EXPECT_EQ(source.policies[i].demand, result.policies[i].demand);
    EXPECT_EQ(source.land[i].farmland, result.land[i].farmland);
  }
  for (unsigned i = 0; i < result.centers.size(); ++i) {
    EXPECT_EQ(source.centers[i].id, result.centers[i].id);
    EXPECT_EQ(source.centers[i].population, result.centers[i].population);
  }
  auto id = source.centers.front().id;
  auto base = source.local(id).key();
  auto journal = dir / "city";
  auto changes = readChanges(journal, base);
  appendChange(journal, changes, 274, {true, 0});
  EXPECT_EQ(changes, readChanges(journal, replay(path).local(id).key()));
  saveRecipe(dir / "copy", result);
  EXPECT_EQ(bytes(path), bytes(dir / "copy"));
  EXPECT_THROW(saveRecipe(journal, result), std::system_error);
  EXPECT_EQ(changes, readChanges(journal, base));
}

TEST_F(Replay, RejectsTruncationCorruptionAndOutdatedVersions) {
  auto plan = planSettlements(config);
  saveRecipe(path, plan);
  const auto data = bytes(path);
  const auto other = dir / "bad";
  auto reject = [&](const std::string &value) {
    std::ofstream(other, std::ios::binary) << value;
    EXPECT_THROW(replay(other), std::exception);
  };
  for (unsigned i = 0; i < data.size(); ++i)
    reject(data.substr(0, i));
  reject(data + "\n");
  reject(data + std::string(262144, '0'));
  ASSERT_GE(data.size(), 10u);
  auto modified = data;
  modified[7] = '2';
  reject(modified);
  modified = data;
  modified[9] = '9';
  reject(modified);
  modified = data;
  auto seed = data.find(" 93264 ");
  ASSERT_NE(seed, std::string::npos);
  modified[seed + 1] = '8';
  reject(modified);
  auto line = data.find("\n12 ");
  auto last = data.find("\n31 ");
  ASSERT_LT(line, last);
  ASSERT_NE(last, std::string::npos);
  modified = data;
  modified.replace(last + 1, 2, "12");
  reject(modified);
  reject(data.substr(0, line) + data.substr(last, data.size() - last - 1) +
         data.substr(line, last - line) + "\n");
  ++plan.config.population;
  EXPECT_THROW(saveRecipe(dir / "stale", plan), std::invalid_argument);
  EXPECT_FALSE(fs::exists(dir / "stale"));
}

TEST_F(Replay, OnlyOneConcurrentPublisherAndNoFollow) {
  auto a = planSettlements(config);
  config.world.seed++;
  auto b = planSettlements(config);
  auto publish = [](const auto &destination, const auto &plan) {
    try {
      saveRecipe(destination, plan);
      return true;
    } catch (const std::system_error &) {
      return false;
    }
  };
  auto job = std::async(std::launch::async, [&] { return publish(path, a); });
  auto second = publish(path, b);
  EXPECT_NE(second, job.get());
  EXPECT_EQ(replay(path).id, second ? b.id : a.id);
  EXPECT_EQ(
      std::distance(fs::directory_iterator(dir), fs::directory_iterator()), 1);
  EXPECT_THROW(saveRecipe(dir / "missing" / "world", a), std::system_error);
  auto link = dir / "alias";
  fs::create_symlink(path, link);
  EXPECT_THROW(replay(link), std::system_error);
  EXPECT_THROW(saveRecipe(link, a), std::system_error);
  EXPECT_THROW(replay(dir), std::runtime_error);
}
} // namespace
} // namespace omg::city
