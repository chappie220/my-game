#include "game/gameplay/home_tour.hpp"
#include "game/runtime/home_mesh.hpp"
#include <algorithm>
#include <future>
#include <gtest/gtest.h>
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
} // namespace
