#include "engine/settlement/replay.hpp"
#include "engine/planet/macro_field.hpp"
#include "engine/environment/world.hpp"
#include "engine/settlement/edits.hpp"
#include <fstream>
#include <future>
#include <gtest/gtest.h>
#include "tests/capture_directory.hpp"
#ifdef _WIN32
#include <windows.h>
#endif
namespace omg::city {
namespace {
namespace fs = std::filesystem;
struct Replay : testing::Test {
  fs::path dir, path;
  GlobalConfig config;
  void SetUp() override {
    dir = captureDirectory("omg-recipe-");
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
    std::ifstream in(file, std::ios::binary);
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

TEST_F(Replay, LegacyProceduralRecipeBytesAndIdentityDoNotChange) {
  GlobalConfig legacy;
  legacy.level = 1;
  legacy.world.seed = 93264;
  legacy.population = 3642211;
  constexpr auto original =
      "OMG-CIV1 3 1 1 2 1 1\n"
      "13423705662835032088 1 93264 1 1 4708598820135501824 1 3642211 0\n";
  std::ofstream(path, std::ios::binary) << original;
  const auto restored = replay(path);
  EXPECT_EQ(restored.config.world.macro, planet::MacroOptions{});
  EXPECT_EQ(restored.id, planId(legacy));
  saveRecipe(dir / "copy", restored);
  EXPECT_EQ(bytes(dir / "copy"), original);
}

TEST_F(Replay, BindsMacroTierAndModelToCanonicalRecipe) {
  config.level = 1;
  config.identities = {{12, Identity::Nanning}};
  config.regionalPopulation = {{12, 10000}};
  const auto offId = planId(config);
  config.world.macro = planet::macroOptions(3);
  const auto highId = planId(config);
  EXPECT_NE(offId, highId);
  auto otherTier = config;
  otherTier.world.macro = planet::macroOptions(5);
  EXPECT_NE(highId, planId(otherTier));
  auto alteredModel = config;
  alteredModel.world.macro.model ^= 1;
  EXPECT_THROW(planId(alteredModel), std::invalid_argument);

  const auto source = planSettlements(config);
  saveRecipe(path, source);
  const auto data = bytes(path);
  const auto marker = data.find("\nmacro 1 3 ");
  ASSERT_NE(marker, data.npos);
  auto result = replay(path);
  EXPECT_EQ(result.id, source.id);
  EXPECT_EQ(result.config.world.key(), source.config.world.key());
  EXPECT_EQ(result.config.world.macro, config.world.macro);
  EXPECT_EQ(result.config.identities, config.identities);
  EXPECT_EQ(result.config.regionalPopulation, config.regionalPopulation);
  saveRecipe(dir / "copy", result);
  EXPECT_EQ(bytes(dir / "copy"), data);
  EXPECT_EQ(replay(path, config.world.macro).id, source.id);
  EXPECT_THROW(replay(path, otherTier.world.macro), std::invalid_argument);
  EXPECT_THROW(replay(path, planet::MacroOptions{}), std::invalid_argument);

  auto bad = data;
  bad[marker + 9] = '0'; // enabled block cannot encode tier zero
  std::ofstream(dir / "bad", std::ios::binary) << bad;
  EXPECT_THROW(replay(dir / "bad"), std::exception);
  bad = data;
  bad[marker + 9] = '5'; // stale plan ID for a different tier
  std::ofstream(dir / "bad", std::ios::binary) << bad;
  EXPECT_THROW(replay(dir / "bad"), std::exception);
}

TEST_F(Replay, OnlyOneConcurrentPublisher) {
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
  EXPECT_THROW(replay(dir), std::runtime_error);
}

TEST_F(Replay, RejectsSymbolicLinks) {
  auto plan = planSettlements(config);
  saveRecipe(path, plan);
  auto link = dir / "alias";
  std::error_code error;
  fs::create_symlink(path, link, error);
#ifdef _WIN32
  if (error.value() == ERROR_PRIVILEGE_NOT_HELD)
    GTEST_SKIP() << "Windows requires symlink creation privileges for this fixture";
#endif
  ASSERT_FALSE(error) << error.message();
  EXPECT_THROW(replay(link), std::system_error);
  EXPECT_THROW(saveRecipe(link, plan), std::system_error);
}
} // namespace
} // namespace omg::city
