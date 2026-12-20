#include "engine/settlement/approach.hpp"
#include "game/gameplay/home_tour.hpp"
#include "game/runtime/home_mesh.hpp"
#include "game/runtime/home_scene.hpp"
#include <algorithm>
#include <cstdlib>
#include <future>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>
#include <numbers>
#include <set>

namespace {
namespace home = omg::city::home;
using namespace omg::city;
Request plain() {
  Request r;
  r.config = scenario("plain");
  r.config.world.seed = 74821;
  return r;
}
TEST(HomeLayout, SurveyRebuildPreservesClearanceLinksAndIdentities) {
  auto snapshot = generate(plain());
  auto &homes = snapshot.buildings;
  ASSERT_EQ(homes.size(), 32);
  auto regenerate = [&](size_t i) {
    return home::layout(homes[i], snapshot.utilities,
                        std::cref(*snapshot.grid));
  };
  std::map<Id, home::Plan> plans;
  std::set<Id> assigned;
  for (size_t i = 0; i < homes.size(); i++) {
    auto &b = homes[i];
    auto h = regenerate(i);
    ASSERT_TRUE(h) << b.id;
    ASSERT_EQ(h->levels.size(), b.floors);
    ASSERT_EQ(h->stairs.size() + 1, b.floors);
    EXPECT_EQ(h->doors.front().id, envelope(b, snapshot.utilities).entrance.id);
    EXPECT_NEAR(
        glm::distance(h->world({h->doors.front().closed.center().x, 0., 0.}),
                      home::Vec(b.entrance, b.base)),
        0., 1.e-7);
    for (auto &r : h->rooms) {
      ASSERT_TRUE(assigned.insert(r.id).second);
      EXPECT_EQ(r.id, home::roomAt(*h, r.clear.center()));
      EXPECT_GT(r.clear.size().x, 1.14);
      EXPECT_GT(r.clear.size().y, 2.5);
      EXPECT_GT(r.clear.size().z, 2.65);
    }
    std::set<Id> reach{0};
    for (auto &stair : h->stairs) {
      ASSERT_LT(stair.well.size().z / (2 * stair.count), .191);
      EXPECT_GT(stair.well.hi.y - stair.landing, .95);
      for (auto &slab : h->surfaces) {
        if (std::abs(slab.hi.z - stair.well.hi.z) > .001)
          continue;
        auto d =
            glm::min(slab.hi, stair.well.hi) - glm::max(slab.lo, stair.well.lo);
        EXPECT_LE(std::min(d.x, d.y), .000001);
      }
    }
    for (auto &d : h->doors)
      ASSERT_TRUE(assigned.insert(d.id).second);
    for (auto &w : h->windows) {
      ASSERT_TRUE(assigned.insert(w.id).second);
      ASSERT_NE(std::ranges::find(h->rooms, w.room, &home::Room::id),
                h->rooms.end());
    }
    for (unsigned j = 0; j <= b.floors; ++j) {
      for (auto &d : h->doors)
        if (reach.contains(d.from))
          reach.insert(d.to);
      for (auto &s : h->stairs)
        if (reach.contains(s.lower))
          reach.insert(s.upper);
    }
    EXPECT_EQ(reach.size(), h->rooms.size() + 1);
    auto air = home::initial(*h, {});
    EXPECT_EQ(air.air.size(), h->rooms.size());
    plans.emplace(b.id, std::move(*h));
  }
  auto alternate = std::async(std::launch::async, [&] {
    for (size_t j = homes.size(); j > 0; --j)
      if (regenerate(j - 1) != plans.at(homes[j - 1].id))
        return false;
    return true;
  });
  for (size_t j = 1; j < homes.size(); j += 2)
    EXPECT_EQ(regenerate(j), plans.at(homes[j].id));
  EXPECT_TRUE(alternate.get());
}

TEST(HomeLayout, BadSurveyAndCourtyardCannotPublishSealedRoom) {
  auto snapshot = generate(plain());
  auto e = envelope(snapshot.buildings.front(), snapshot.utilities);
  EXPECT_FALSE(home::layout(e, 2.6));
  EXPECT_FALSE(home::layout(e, std::numeric_limits<double>::quiet_NaN()));
  auto malformed = e;
  malformed.floors.front().inside[3].x += .7;
  EXPECT_FALSE(home::layout(malformed, .18));
  e.floors.front().courtyard = e.floors.front().inside;
  EXPECT_FALSE(home::layout(e, .18));
}

TEST(HomeSession, RoutedInputsReturnToStreetAtAnyRenderingRate) {
  auto req = plain();
  auto snapshot = generate(req);
  home::Neighborhood a(snapshot, req.config, {}, req.key()),
      b(snapshot, req.config, {}, req.key());
  auto initial = a.session();
  home::Tour first(a, "home"), second(b, "home");
  std::set<home::Purpose> interests;
  bool upstairs = false;
  for (unsigned i = 0; i < 215; i++) {
    first.advance(a, i, 215);
    auto &p = a.residence(a.start()).plan;
    if (a.room()) {
      auto room = std::ranges::find(p.rooms, a.room(), &home::Room::id);
      ASSERT_NE(room, p.rooms.end());
      interests.insert(room->purpose);
      upstairs |= room->floor > 0;
    }
  }
  second.advance(b, 0, 1);
  EXPECT_EQ(a.session().feet, b.session().feet);
  EXPECT_EQ(a.session().homes, b.session().homes);
  EXPECT_NEAR(glm::distance(a.session().feet, initial.feet), 0., .01);
  EXPECT_TRUE(upstairs);
  EXPECT_TRUE(interests.contains(home::Purpose::Living));
  EXPECT_TRUE(interests.contains(home::Purpose::Bedroom));
  EXPECT_FALSE(a.room());
  EXPECT_EQ(a.session().homes.at(a.start()).doors.front(), 0.);
}

omg::Mesh paths(const Snapshot &s) {
  omg::Mesh m;
  for (auto &b : s.buildings) {
    auto parcel = std::ranges::find(s.parcels, b.parcel, &Parcel::id);
    if (parcel == s.parcels.end())
      throw std::logic_error("building has no parcel");
    home::appendApproach(m, *s.grid, *parcel, b);
  }
  return m;
}

TEST(HomeSession, StreetAndExposedSoilBothReachTheHillsideDoor) {
  Request r;
  r.config = scenario("mountain");
  r.config.world.seed = 74821;
  r.config.rings = 2;
  r.config.kind = Kind::Town;
  auto s = generate(r);
  ASSERT_TRUE(s.grid);
  auto mesh = paths(s);
  // The Windows survey publishes different hillside lots for seed 74821.
#ifdef _WIN32
  constexpr Id houses[]{15438566584633833833ULL, 11297533308756163041ULL};
#else
  constexpr Id houses[]{15366772716325544494ULL, 15242912516225076159ULL};
#endif
  for (Id id : houses) {
    SCOPED_TRACE(id);
    home::Neighborhood entry(s, r.config, mesh, r.key(), id);
    auto &p = entry.residence(id).plan;
    auto &door = p.doors.front();
    auto &toe = *std::ranges::min_element(p.surfaces, {},
                                          [](auto &b) { return b.lo.y; });
    for (double x : {-.53, -.105, 0., .105, .53}) {
      auto start = p.world(
          {door.closed.center().x + x, toe.lo.y - home::bodyRadius, 0.});
      double ground = (*s.grid)(Point(start)).height - p.origin.z;
      EXPECT_LE(toe.hi.z - ground, home::stepHeight);
      EXPECT_LE(toe.lo.z, ground);
    }
    home::Tour(entry, "doorstep").advance(entry, 0, 1);
    EXPECT_EQ(entry.room(), door.to);
    auto &state = entry.session().homes.at(id);
    EXPECT_FALSE(state.locked());
    EXPECT_EQ(state.targetDegrees.front(), 0u);
    EXPECT_EQ(state.doors.front(), 0.);
    home::Neighborhood roundTrip(s, r.config, mesh, r.key(), id);
    auto street = roundTrip.session().feet;
    home::Tour(roundTrip, "home").advance(roundTrip, 0, 1);
    EXPECT_FALSE(roundTrip.room());
    EXPECT_LT(glm::distance(roundTrip.session().feet, street), .07);
  }
}

TEST(HomeSession, CrossTheOpenDoorAndWalkAroundTheShelfToAWindow) {
  struct Address {
    const char *name;
    unsigned rings;
    Id id;
  };
#ifdef _WIN32
  constexpr Id floodAddress = 8883425556124015736ULL;
#else
  constexpr Id floodAddress = 15607605526740795978ULL;
#endif
  constexpr Address cases[]{{"bay", 1, 10363604781334834977ULL},
                            {"irregular", 1, 12611820492644126841ULL},
                            {"coast", 1, 2333323372171896682ULL},
                            {"flood", 4, floodAddress}};
  for (auto [name, rings, id] : cases) {
    SCOPED_TRACE(name);
    Request r;
    r.config = scenario(name);
    r.config.world.seed = 74821;
    r.config.rings = rings;
    if (rings > 1)
      r.config.kind = Kind::Urban;
    auto s = generate(r);
    ASSERT_TRUE(s.grid);
    auto mesh = paths(s);
    home::Neighborhood game(s, r.config, mesh, r.key(), id);
    home::Tour(game, "window").advance(game, 0, 1);
    auto focus = game.action();
    ASSERT_EQ(focus.target, home::Target::Window);
    auto &open = game.session().homes.at(id).windows;
    EXPECT_EQ(std::ranges::count(open, true), 1);
    EXPECT_TRUE(open.at(focus.index));
    auto &pane = game.residence(id).plan.windows.at(focus.index);
    EXPECT_EQ(pane.room, game.room());
    EXPECT_TRUE(pane.operable);
  }
}

TEST(HomeSession, RotatedSurveyPreservesSupportOnExactStairEdges) {
  auto req = plain();
  auto s = generate(req);
  unsigned exercised = 0;
  for (auto &b : s.buildings) {
    if (b.floors < 2)
      continue;
    auto plan = home::layout(b, s.utilities, std::cref(*s.grid));
    ASSERT_TRUE(plan);
    auto &p = *plan;
    auto state = home::initial(p, {});
    home::Collision c{p, {}, state.doors, {}};
    for (auto &flight : p.stairs) {
      auto &well = flight.well;
      auto x = well.center().x + .59;
      auto feet = p.local(p.world({x, well.lo.y - .025, well.lo.z}));
      ASSERT_TRUE(home::canStand(c, feet));
      for (unsigned i = 0; i < flight.count; ++i) {
        auto y =
            glm::mix(well.lo.y, flight.landing, double(i) / (flight.count - 1));
        feet = home::walk(c, feet, {0., y - feet.y});
        ASSERT_NEAR(feet.y, y, 1.e-8);
        feet = p.local(p.world(feet));
        ASSERT_TRUE(home::canStand(c, feet)) << b.id << " " << i;
        ++exercised;
      }
      EXPECT_NEAR(feet.z, well.center().z, 1.e-8);
      feet = home::walk(c, feet, {0., well.lo.y - .30 - feet.y});
      EXPECT_NEAR(feet.z, well.lo.z, 1.e-8);
    }
  }
  EXPECT_GT(exercised, 190u);
}

TEST(HomeSession, WalkToAWindowVentilateAndReloadTheOccupiedRoom) {
  auto req = plain();
  auto s = generate(req);
  auto folder =
      (std::filesystem::temp_directory_path() / "omg-walk-checkpoint-XXXXXX")
          .string();
  ASSERT_NE(mkdtemp(folder.data()), nullptr);
  struct Cleanup {
    std::string path;
    ~Cleanup() { std::filesystem::remove_all(path); }
  } cleanup{folder};
  auto slot = std::filesystem::path(folder) / "home";
  home::Neighborhood game(s, req.config, {}, req.key(), {}, slot);
  EXPECT_FALSE(game.light());
  EXPECT_FALSE(game.use());
  home::Tour tour(game, "window");
  tour.advance(game, 0, 1);
  auto id = game.start();
  auto &p = game.residence(id).plan;
  auto focus = game.action();
  ASSERT_EQ(focus.target, home::Target::Window);
  ASSERT_LT(focus.index, p.windows.size());
  auto &state = game.session().homes.at(id);
  ASSERT_TRUE(state.windows.at(focus.index));
  auto r = std::ranges::find(p.rooms, game.room(), &home::Room::id);
  ASSERT_NE(r, p.rooms.end());
  ASSERT_EQ(r->id, p.windows[focus.index].room);
  auto index = r - p.rooms.begin();
  ASSERT_GT(state.air[index].window, 0.);
  ASSERT_EQ(state.air[index].occupants, 1);
  EXPECT_TRUE(game.light());
  EXPECT_FALSE(state.lights[index]);
  game.save();
  home::Neighborhood restored(s, req.config, {}, req.key(), {}, slot);
  ASSERT_EQ(restored.session().homes, game.session().homes);
  EXPECT_EQ(restored.session().feet, game.session().feet);
  EXPECT_EQ(restored.session().seconds, game.session().seconds);
  EXPECT_EQ(restored.room(), r->id);
  ASSERT_TRUE(restored.use());
  for (int i = 0; i < 1200; ++i) {
    restored.step({}, .1);
    game.step({}, .1);
  }
  auto &sealed = restored.session().homes.at(id).air[index];
  EXPECT_EQ(sealed.window, 0.);
  EXPECT_GT(sealed.co2Ppm(), state.air[index].co2Ppm());
  EXPECT_EQ(sealed.equipment, 0.);
  EXPECT_EQ(game.session().seconds, restored.session().seconds);
}
TEST(HomeSession, NightLightsAreLocalToTheSelectedRoom) {
  auto req = plain();
  auto s = generate(req);
  home::Neighborhood game(s, req.config, {}, req.key(), {}, {}, 21.);
  home::Tour tour(game, "lights-out");
  tour.advance(game, 0, 1);
  auto &state = game.session().homes.at(game.start());
  EXPECT_EQ(std::ranges::count(state.lights, false), 1);
  ASSERT_TRUE(game.light());
  EXPECT_EQ(std::ranges::count(state.lights, false), 0);
  home::Intent turnAway{.turn = std::numbers::pi, .tilt = 1.5};
  game.step(turnAway, 1. / 60.);
  EXPECT_FALSE(game.use());
}
TEST(HomeScene, LightHeightsAndFadeIntervalsMatchSurveySpace) {
  auto req = plain();
  auto s = generate(req);
  home::Neighborhood game(s, req.config, {}, req.key());
  auto &plan = game.residence(game.start()).plan;
  auto target = plan.world(plan.levels.front().inside.center());
  home::HomeScene view;
  omg::Frame frame;
  frame.viewProjection =
      glm::mat4(glm::orthoRH_ZO(-20., 20., -20., 20., .1, 100.) *
                glm::lookAtRH(target + home::Vec(0., 0., 40.), target,
                              home::Vec(0., 1., 0.)));
  for (double distance : {.5, 14.001, 18., 22.90, 22.95, 23., 24.}) {
    frame.draws.clear();
    frame.eyeWorld = glm::vec3(
        plan.world({plan.doors.front().closed.center().x, -distance, 1.6}));
    view.draw(frame, game, .016);
    ASSERT_FALSE(frame.draws.empty());
    if (distance < 1.) {
      ASSERT_FALSE(frame.lights.empty());
      for (auto &light : frame.lights) {
        EXPECT_GT(light.positionRange.z, light.params.z);
        EXPECT_LT(light.positionRange.z, light.params.w);
      }
    }
    for (auto &draw : frame.draws) {
      auto mask = draw.coverage;
      EXPECT_GT(std::round(mask.upper * 2047), std::round(mask.lower * 2047));
      if (distance >= 22.95 &&
          draw.material.model != omg::Material::Model::Standard) {
        EXPECT_GT(
            glm::distance(glm::vec3(draw.model[3]), glm::vec3(plan.origin)),
            .01f);
      }
    }
  }
}
} // namespace
