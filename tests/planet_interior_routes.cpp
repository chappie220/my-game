#include "engine/settlement/global.hpp"
#include "game/runtime/planet_city.hpp"
#include "tests/planet_stair_audit.hpp"
#include <chrono>
#include <filesystem>
#include <gtest/gtest.h>
#include <iostream>
#include <numeric>

namespace {
using namespace omg;
using namespace city::home;
namespace walkable = settlement::walkable;

struct Slot {
  std::filesystem::path dir =
      std::filesystem::temp_directory_path() /
      ("omg-real-home-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()));
  Slot() {
    if (!std::filesystem::create_directory(dir))
      throw std::runtime_error("duplicate temporary save slot");
  }
  ~Slot() {
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
  }
};

TEST(PlanetAllInteriors, StreetDoorStairsAndWorldSave) {
  auto world = city::planSettlements({});
  constexpr city::Id place = 14891676709917541022ull;
  city::Request r{};
  r.config = world.local(place);
  r.deferPavement = r.planetFacades = true;
  auto lease = std::make_shared<city::Snapshot>(city::generate(r));
  const auto &def = world.config.world;
  auto site = walkable::trySelectPlayableSite(*lease, def.seed).value();
  std::vector<walkable::StreetProp> street;
  walkable::PlanetCity district(site, lease, place, def.seed, street,
                                [](walkable::Point) { return true; });
  Slot dir;
  for (auto route : {"factory_interior", "courtyard_interior", "civic_interior",
                     "compact_interior", "tower_lobby_or_upper"}) {
    SCOPED_TRACE(route);
    std::cout << "walk " << route << std::endl;
    ASSERT_TRUE(district.visitHome({}, route));
    ASSERT_TRUE(district.room());
    planet::WorldSave slot;
    slot.grounded = true;
    slot.expedition.up = lease->site.candidates.at(*lease->site.chosen).up;
    slot.expedition.altitude = 1.75;
    slot.hour = 14.;
    slot.profile = character::randomize(def.seed);
    auto &d = slot.district.emplace();
    d.place = place;
    d.surveyUp = slot.expedition.up;
    d.cars = {{{vehicles::Model::electric, -31, -2.95f, -.057f},
               {vehicles::Model::trail, 12, 3, -.057f}}};
    district.capture(d);
    const auto &p = district.floorPlan(d.building.value());
    ASSERT_EQ(d.doors.front().progress, 1.);
    ASSERT_EQ(d.rooms.size(), p.rooms.size());
    auto open = std::ranges::find(p.windows, true, &Window::operable);
    ASSERT_NE(open, p.windows.end());
    d.windows[open - p.windows.begin()] = 1.;
    const auto path = dir.dir / route;
    planet::saveWorld(path, def, slot);
    auto loaded = planet::loadWorld(path, def).value();
    ASSERT_EQ(loaded.district->rooms, d.rooms);
    district.restore(*loaded.district, {});
    planet::DistrictState restored;
    district.capture(restored);
    EXPECT_EQ(restored.windows, d.windows);
    EXPECT_EQ(restored.doors, d.doors);
    EXPECT_EQ(restored.building, d.building);
    EXPECT_EQ(restored.floor, d.floor);
    EXPECT_LT(glm::distance(restored.feet, d.feet), 1.e-7);
    district.step({}, 1. / 60., {}, 1.);
    ASSERT_TRUE(district.room());
    std::vector<Box> furniture;
    for (const auto &room : p.rooms) {
      auto f = furnish(p, room);
      furniture.insert(furniture.end(), f.obstacles.begin(), f.obstacles.end());
    }
    ASSERT_NO_FATAL_FAILURE(audit::climb(p, furniture));
    district.depart();
  }
}

TEST(PlanetAllInteriors, GradedPorchAndHighBayLimits) {
  auto world = city::planSettlements({});
  city::Request request{};
  request.config = world.local(14891676709917541022ull);
  request.planetFacades = true;
  request.deferPavement = true;
  auto lease = city::generate(request);
  const auto &building = *std::ranges::find(lease.buildings, city::Use::House,
                                            &city::Building::use);
  auto e = city::envelope(building, lease.utilities);
  // Stress the actual surveyed footprint independently of the default
  // district's mild grade. No artificial parcel or test level is generated.
  constexpr double rise = 1.82;
  auto p = layout(e, rise).value();
  auto x = p.doors.front().passage().center().x;
  double toe = 0.;
  unsigned treads = 0;
  for (auto &s : p.surfaces)
    if (s.hi.y <= 0.) {
      ++treads;
      EXPECT_LT(s.lo.z, -rise);
      toe = std::min(toe, s.lo.y);
    }
  ASSERT_GT(treads, 7u);
  std::vector<double> open(p.doors.size(), 1.);
  Collision c{p, {}, open, [&](city::Point) { return -rise; }};
  auto start = Vec{x, toe - .5, -rise};
  auto landing = walk(c, start, {0, .97 - toe});
  EXPECT_NEAR(landing.z, 0., 1.e-6);
  EXPECT_NEAR(landing.y, .47, 1.e-6);
  auto mill = *std::ranges::find(lease.buildings, city::Use::Factory,
                                 &city::Building::use);
  auto floor = city::envelope(mill, lease.utilities).floors.front();
  mill.floors = 2;
  mill.height += 15. - (floor.ceiling - floor.base + .20);
  auto industrial = layout(city::envelope(mill, lease.utilities), .18).value();
  ASSERT_EQ(industrial.stairs.size(), 1u);
  ASSERT_NO_FATAL_FAILURE(audit::climb(industrial, {}));
  // Use the same parcel and door centre with a three-storey narrow section.
  auto narrow = building;
  auto axis = glm::normalize(narrow.footprint[1] - narrow.footprint[0]);
  auto behind = narrow.footprint[3] - narrow.footprint[0];
  narrow.footprint[0] = narrow.entrance - 1.82 * axis;
  narrow.footprint[1] = narrow.entrance + 1.82 * axis;
  narrow.footprint[2] = narrow.footprint[1] + behind;
  narrow.footprint[3] = narrow.footprint[0] + behind;
  auto flat = layout(city::envelope(narrow, lease.utilities), .18).value();
  std::vector<Box> fittings;
  for (const auto &room : flat.rooms) {
    auto fit = furnish(flat, room);
    ASSERT_TRUE(fit.core);
    fittings.insert(fittings.end(), fit.obstacles.begin(), fit.obstacles.end());
  }
  ASSERT_NO_FATAL_FAILURE(audit::climb(flat, fittings));
  e.floors.front().inside[0].x = std::numeric_limits<double>::quiet_NaN();
  EXPECT_THROW(layout(e, .18), std::invalid_argument);
}
} // namespace
