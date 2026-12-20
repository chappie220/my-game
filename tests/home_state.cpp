#include "engine/persistence/home_save.hpp"
#include "save_link.hpp"
#include <cstdlib>
#include <fstream>
#include <future>
#include <gtest/gtest.h>

namespace omg::city::home {
namespace {
Plan samplePlan(Id id = 100) {
  Plan p;
  p.building = id;
  p.powered = true;
  p.thickness = .25;
  p.levels = {{1, {{.25, .25, 0}, {6, 6, 3}}},
              {2, {{.25, .25, 3.2}, {6, 6, 6.2}}}};
  p.rooms = {{3, 0, Purpose::Hall, {{.25, .25, 0}, {3, 6, 3}}},
             {4, 0, Purpose::Living, {{3.1, .25, 0}, {6, 6, 3}}},
             {5, 1, Purpose::Hall, p.levels[1].inside}};
  p.doors = {{6, 0, 3, {{1, .1, 0}, {2, .15, 2}}, {1, 0}},
             {7, 3, 4, {{3, 1, 0}, {3.1, 2, 2}}, {0, 1}}};
  p.windows = {{8, 4, 1, {{6, 2, 1}, {6.25, 4, 2.2}}, true}};
  p.stairs = {{3, 5, {{.25, 2, 0}, {3, 6, 3.2}}, 5., 9}};
  return p;
}

TEST(HomeAir, VolumesForcingAndOccupancyMatchActualCompartments) {
  auto p = samplePlan();
  auto s = initial(p, {});
  ASSERT_EQ(s.air.size(), 3u);
  EXPECT_NEAR(s.air[1].volume, 2.9 * 5.75 * 3., 1e-12);
  EXPECT_NEAR(s.air[1].glazing, 2.4 * .28, 1e-12);
  EXPECT_EQ(s.air[0].glazing, 0.);
  EXPECT_EQ(s.doors, (std::vector<double>{0, 1}));
  s.doors[1] = 0;
  auto dark = s;
  dark.lights[1] = false;
  ventilate(p, dark, {}, 1800, 0);
  auto occupied = s;
  ventilate(p, occupied, {}, 1800, 4);
  ventilate(p, s, {}, 1800, 0);
  EXPECT_GT(occupied.air[1].co2Ppm(), s.air[1].co2Ppm());
  EXPECT_GT(occupied.air[1].vapor, s.air[1].vapor);
  EXPECT_GT(occupied.air[1].kelvin, s.air[1].kelvin);
  EXPECT_GT(s.air[1].kelvin, dark.air[1].kelvin);
  EXPECT_EQ(occupied.air[0], s.air[0]);
  EXPECT_EQ(occupied.air[2], s.air[2]);
  p.powered = false;
  auto off = initial(p, {});
  off.doors[1] = 0;
  EXPECT_FALSE(off.lights[1]);
  ventilate(p, off, {.solar = 300.}, 1800, 0);
  EXPECT_EQ(off.air[1].equipment, 0.);
  EXPECT_GT(off.air[1].kelvin, s.air[1].kelvin);
  EXPECT_DOUBLE_EQ(off.air[2].kelvin, 293.15);
}

TEST(HomeAir, OutdoorAirFollowsEntryFractionAndOperableWindow) {
  auto p = samplePlan();
  auto sealed = initial(p, {});
  sealed.doors[1] = 0;
  auto half = sealed, full = sealed;
  half.doors[0] = .5;
  full.doors[0] = 1.;
  full.windows[0] = true;
  env::Outdoor weather{.kelvin = 284., .humidity = .2, .tracerDensity = 1.};
  for (auto s : {&sealed, &half, &full})
    for (int tick = 0; tick < 300; ++tick)
      ventilate(p, *s, weather, 1, 0);
  EXPECT_LT(sealed.air[0].tracer, half.air[0].tracer);
  EXPECT_LT(half.air[0].tracer, full.air[0].tracer);
  EXPECT_EQ(half.air[1], sealed.air[1]);
  EXPECT_GT(full.air[1].tracer, sealed.air[1].tracer);
  EXPECT_LT(full.air[1].kelvin, sealed.air[1].kelvin);
  EXPECT_LT(full.air[1].vapor, sealed.air[1].vapor);
}

TEST(HomeAir, StairAndOpenDoorExchangeWithAdjacentZonesOnly) {
  auto p = samplePlan();
  auto opened = initial(p, {});
  opened.air[1].tracer = 120;
  auto closed = opened;
  closed.doors[1] = 0;
  ventilate(p, closed, {}, 600, 0);
  EXPECT_EQ(closed.air[0].tracer, 0.);
  EXPECT_EQ(closed.air[2].tracer, 0.);
  ventilate(p, opened, {}, 1, 0);
  EXPECT_GT(opened.air[0].tracer, 0.);
  EXPECT_EQ(opened.air[2].tracer, 0.);
  ventilate(p, opened, {}, 1, 0);
  EXPECT_GT(opened.air[2].tracer, 0.);
}

TEST(HomeAir, InvalidTopologyAndDeferredFailuresLeaveAirUnchanged) {
  auto p = samplePlan();
  auto s = initial(p, {});
  const auto before = s;
  ventilate(p, s, {}, 0, 3);
  EXPECT_EQ(s, before);
  EXPECT_THROW(ventilate(p, s, {}, 1, 999), std::invalid_argument);
  EXPECT_THROW(ventilate(p, s, {}, 86401, 3), std::invalid_argument);
  EXPECT_THROW(ventilate(p, s, {.humidity = 2.}, 1, 3), std::invalid_argument);
  EXPECT_EQ(s, before);
  s.doors[0] = 1.01;
  EXPECT_THROW(ventilate(p, s, {}, 1, 0), std::invalid_argument);
  s = before;
  s.windows[0] = true;
  p.windows[0].operable = false;
  EXPECT_THROW(ventilate(p, s, {}, 1, 0), std::invalid_argument);
  EXPECT_EQ(s.air, before.air);
  p.stairs[0].upper = 12345;
  EXPECT_THROW(initial(p, {}), std::invalid_argument);
  p = samplePlan();
  p.rooms[1].id = p.rooms[0].id;
  EXPECT_THROW(initial(p, {}), std::invalid_argument);
}

namespace fs = std::filesystem;
class HomeSlot : public testing::Test {
protected:
  const std::string world = "city/74821/街区";
  fs::path dir, path, prev;
  Plan a = samplePlan(123), b = samplePlan(456);
  FindPlan find = [&](Id id) {
    return id == a.building ? &a : id == b.building ? &b : nullptr;
  };
  void SetUp() override {
    auto temp = (fs::temp_directory_path() / "omg-home-test-XXXXXX").string();
    ASSERT_NE(mkdtemp(temp.data()), nullptr);
    dir = temp;
    path = dir / "住所 1";
    prev = path.string() + ".prev";
    b.origin = {-90, -34, 128};
  }
  void TearDown() override {
    if (!dir.empty())
      fs::remove_all(dir);
  }
  static std::string contents(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>{in}, {}};
  }
  static void writeFile(const fs::path &file, const std::string &bytes) {
    std::ofstream out(file, std::ios::binary);
    out << bytes;
    ASSERT_TRUE(out);
  }
};

TEST_F(HomeSlot, EntranceBoltMotionIsExactAndCannotCoexistWithAnOpenDoor) {
  HomeSave save;
  save.feet = a.world({1., 1., 0.});
  auto &state = save.homes[a.building] = initial(a, {});
  save.homes[b.building] = initial(b, {});
  for (auto [target, travel] : {std::pair{true, .0},
                                {true, .27},
                                {true, 1.},
                                {false, .38},
                                {false, 0.}}) {
    state.boltTarget = target;
    state.deadbolt = travel;
    saveHome(path, world, find, save);
    auto loaded = loadHome(path, world, find);
    ASSERT_TRUE(loaded);
    EXPECT_EQ(loaded->homes, save.homes);
  }
  auto bytes = contents(path);
  state.boltTarget = true;
  for (double value : {-1., 1.01, std::numeric_limits<double>::quiet_NaN()}) {
    state.deadbolt = value;
    EXPECT_THROW(saveHome(path, world, find, save), std::exception);
  }
  state.deadbolt = 1.;
  state.doors[0] = Door::travel(10);
  EXPECT_THROW(saveHome(path, world, find, save), std::exception);
  EXPECT_THROW(ventilate(a, state, {}, 1., 0), std::invalid_argument);
  state.doors[0] = 0.;
  state.targetDegrees[0] = 10;
  EXPECT_THROW(saveHome(path, world, find, save), std::exception);
  EXPECT_EQ(contents(path), bytes);
}

TEST_F(HomeSlot, MultiHomeRestartAndClimateReplayAreExact) {
  EXPECT_FALSE(loadHome(path, world, find));
  HomeSave save;
  save.feet = a.world({3.55, 2.01, 0});
  save.yaw = 4.987654321;
  save.pitch = -.63;
  save.seconds = 12345.6789;
  auto &first = save.homes[a.building] = initial(a, {});
  auto &second = save.homes[b.building] = initial(b, {.kelvin = 284.5});
  first.targetDegrees[0] = 40;
  first.doors[0] = .2718;
  second.windows[0] = true;
  env::Outdoor weather{.kelvin = 292., .humidity = .78, .solar = 275.};
  ventilate(a, first, weather, 600, 4);
  ventilate(b, second, weather, 60, 0);
  second.lights[2] = false;
  saveHome(path, world, find, save);
  EXPECT_EQ(save.revision, 1u);
  auto read = loadHome(path, world, find);
  ASSERT_TRUE(read);
  EXPECT_FALSE(read->recovered);
  EXPECT_EQ(read->feet, save.feet);
  EXPECT_EQ(read->yaw, save.yaw);
  EXPECT_EQ(read->pitch, save.pitch);
  EXPECT_EQ(read->seconds, save.seconds);
  ASSERT_EQ(read->homes, save.homes);
  for (HomeSave *step : {&save, &*read}) {
    ventilate(a, step->homes.at(a.building), weather, 42, 3);
    ventilate(b, step->homes.at(b.building), weather, 42, 0);
  }
  EXPECT_EQ(read->homes, save.homes);
}

TEST_F(HomeSlot, RecoveryPreservesIntactGenerationAndAllItsHomes) {
  HomeSave s;
  s.homes[a.building] = initial(a, {});
  saveHome(path, world, find, s);
  auto first = contents(path);
  s.seconds = 100;
  s.homes[b.building] = initial(b, {});
  saveHome(path, world, find, s);
  EXPECT_EQ(contents(prev), first);
  auto broken = contents(path);
  broken[broken.size() - 9] ^= 1;
  writeFile(path, broken);
  auto restored = loadHome(path, world, find);
  ASSERT_TRUE(restored);
  EXPECT_TRUE(restored->recovered);
  EXPECT_EQ(restored->revision, 1u);
  EXPECT_EQ(restored->seconds, 0);
  EXPECT_EQ(restored->homes.size(), 1u);
  restored->seconds = 99;
  saveHome(path, world, find, *restored);
  EXPECT_FALSE(restored->recovered);
  EXPECT_EQ(contents(prev), first);
  EXPECT_EQ(loadHome(path, world, find).value().seconds, 99);
  fs::resize_file(path, 14);
  auto recovered = loadHome(path, world, find).value();
  EXPECT_TRUE(recovered.recovered);
  recovered.seconds = 32.;
  saveHome(path, world, find, recovered);
  EXPECT_EQ(loadHome(path, world, find).value().seconds, 32.);
  EXPECT_EQ(contents(prev), first);
  fs::remove(path);
  EXPECT_TRUE(loadHome(path, world, find).value().recovered);
  fs::resize_file(prev, 2);
  EXPECT_THROW(loadHome(path, world, find), std::runtime_error);
}

TEST_F(HomeSlot, ReusedRevisionAfterRecoveryRejectsStaleWriter) {
  HomeSave stale;
  stale.seconds = 10.;
  saveHome(path, world, find, stale);
  stale.seconds = 20.;
  saveHome(path, world, find, stale);
  fs::resize_file(path, fs::file_size(path) - 2);
  auto fresh = loadHome(path, world, find).value();
  ASSERT_TRUE(fresh.recovered);
  fresh.seconds = 320.;
  saveHome(path, world, find, fresh);
  ASSERT_EQ(fresh.revision, stale.revision);
  ASSERT_NE(fresh.sourceChecksum, stale.sourceChecksum);
  stale.seconds = 21.;
  EXPECT_THROW(saveHome(path, world, find, stale), std::runtime_error);
  EXPECT_EQ(loadHome(path, world, find).value().seconds, 320.);
  saveHome(path, world, find, fresh);
  EXPECT_EQ(fresh.revision, 3u);
}

TEST_F(HomeSlot, RejectChangedWorldMissingPlanAndIncompatibleGeometry) {
  HomeSave s;
  saveHome(path, world, find, s);
  s.homes[a.building] = initial(a, {});
  saveHome(path, world, find, s);
  auto original = contents(path);
  EXPECT_THROW(loadHome(path, "wrong", find), std::runtime_error);
  EXPECT_THROW(saveHome(path, "wrong", find, s), std::runtime_error);
  EXPECT_THROW(loadHome(prev, world, find), std::runtime_error);
  auto id = a.building;
  a.building = 999;
  EXPECT_THROW(loadHome(path, world, find), std::runtime_error);
  a.building = id;
  a.rooms[1].id = 1234;
  EXPECT_THROW(loadHome(path, world, find), std::runtime_error);
  a = samplePlan(id);
  a.doors[0].hinge.x -= .1;
  EXPECT_THROW(loadHome(path, world, find), std::runtime_error);
  EXPECT_THROW(saveHome(path, world, find, s), std::runtime_error);
  EXPECT_EQ(contents(path), original);
  writeFile(path, "OMG-HOME-2\n");
  EXPECT_THROW(loadHome(path, world, find), std::runtime_error);
  EXPECT_THROW(saveHome(path, world, find, s), std::runtime_error);
  EXPECT_EQ(contents(path), "OMG-HOME-2\n");
}

TEST_F(HomeSlot, InvalidStateCannotPublish) {
  HomeSave s;
  s.homes[a.building] = initial(a, {});
  saveHome(path, world, find, s);
  auto bytes = contents(path);
  auto invalid = [&](auto change) {
    auto copy = s;
    change(copy, copy.homes.at(a.building));
    EXPECT_ANY_THROW(saveHome(path, world, find, copy));
    EXPECT_EQ(copy.revision, s.revision);
    EXPECT_EQ(contents(path), bytes);
    EXPECT_FALSE(fs::exists(prev));
  };
  invalid([](auto &v, auto &) { v.seconds = -1; });
  invalid([](auto &v, auto &) { v.feet.x = NAN; });
  invalid([](auto &, auto &v) { v.air.pop_back(); });
  invalid([](auto &, auto &v) { v.air[0].co2 = -1; });
  invalid([](auto &, auto &v) { v.air[0].volume *= 2.; });
  invalid([](auto &, auto &v) { v.doors[0] = 1.2; });
  invalid([](auto &, auto &v) { v.targetDegrees[0] = 91; });
  invalid([](auto &, auto &v) { v.targetDegrees[0] = 1; });
  invalid([](auto &, auto &v) { v.targetDegrees.clear(); });
}

TEST_F(HomeSlot, DoesNotReplaceUnrelatedPrimaryBackupOrSymlink) {
  HomeSave s;
  writeFile(path, "private data");
  EXPECT_THROW(saveHome(path, world, find, s), std::runtime_error);
  EXPECT_EQ(contents(path), "private data");
  fs::remove(path);
  saveHome(path, world, find, s);
  auto original = contents(path);
  writeFile(prev, "unrelated");
  EXPECT_THROW(loadHome(path, world, find), std::runtime_error);
  EXPECT_THROW(saveHome(path, world, find, s), std::runtime_error);
  EXPECT_EQ(contents(prev), "unrelated");
  EXPECT_EQ(contents(path), original);
  fs::remove(prev);
  makeLink(path, prev);
#ifdef _WIN32
  const auto attributes = GetFileAttributesW(prev.c_str());
  ASSERT_NE(attributes, INVALID_FILE_ATTRIBUTES);
  ASSERT_NE(attributes & FILE_ATTRIBUTE_REPARSE_POINT, 0u);
#endif
  EXPECT_THROW(saveHome(path, world, find, s), std::runtime_error);
#ifdef _WIN32
  EXPECT_EQ(GetFileAttributesW(prev.c_str()), attributes);
  if (!(attributes & FILE_ATTRIBUTE_DIRECTORY))
    EXPECT_TRUE(fs::is_symlink(prev));
#else
  EXPECT_TRUE(fs::is_symlink(prev));
#endif
  EXPECT_EQ(contents(path), original);
}

TEST_F(HomeSlot, ConcurrentWritersCannotBothPublishTheSameRevision) {
  HomeSave s;
  saveHome(path, world, find, s);
  auto write = [&](HomeSave copy) {
    try {
      saveHome(path, world, find, copy);
      return true;
    } catch (const std::runtime_error &) {
      return false;
    }
  };
  auto one = std::async(std::launch::async, write, s);
  auto two = std::async(std::launch::async, write, s);
  EXPECT_NE(one.get(), two.get());
  EXPECT_EQ(loadHome(path, world, find).value().revision, 2u);
  EXPECT_THROW(saveHome(path, world, find, s), std::runtime_error);
}
} // namespace
} // namespace omg::city::home
