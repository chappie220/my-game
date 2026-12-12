#include "game/gameplay/home_tour.hpp"
#include "game/runtime/door_audio.hpp"
#include "game/runtime/home_door.hpp"
#include <algorithm>
#include <cstdlib>
#include <gtest/gtest.h>
#include <numbers>
#include <set>

namespace omg::city::home {
namespace {
using Kind = DoorEvent::Kind;
constexpr double tick = 1. / 60.;
Request survey() {
  Request r;
  r.config = scenario("plain");
  r.config.world.seed = 74821;
  return r;
}
Vec transform(glm::mat4 matrix, Vec p) {
  return Vec(matrix * glm::vec4(p, 1.f));
}
void inspect(const Mesh &mesh) {
  ASSERT_FALSE(mesh.indices.empty());
  ASSERT_EQ(mesh.indices.size() % 3, 0u);
  for (auto &v : mesh.vertices) {
    ASSERT_TRUE(std::isfinite(glm::length(v.position)));
    ASSERT_TRUE(std::isfinite(glm::length(v.uv)));
    ASSERT_NEAR(glm::length(v.normal), 1.f, 1.e-5f);
    ASSERT_NEAR(glm::dot(glm::vec3(v.tangent), v.normal), 0.f, 1.e-5f);
  }
  for (size_t i = 0; i < mesh.indices.size(); i += 3) {
    auto &a = mesh.vertices.at(mesh.indices[i]);
    auto &b = mesh.vertices.at(mesh.indices[i + 1]);
    auto &c = mesh.vertices.at(mesh.indices[i + 2]);
    auto area = glm::cross(b.position - a.position, c.position - a.position);
    ASSERT_GT(glm::dot(area, a.normal + b.normal + c.normal), 0.f);
  }
}

TEST(HomeDoors, FixedHingeAndMechanicalTimingAgreeWithEveryPhysicalHand) {
  auto r = survey();
  auto s = generate(r);
  Neighborhood game(s, r.config, {}, r.key());
  auto &p = game.residence(game.start()).plan;
  std::set<std::pair<int, int>> hands;
  for (auto &d : p.doors) {
    auto b = d.panel();
    auto spindle = d.spindle();
    auto latchSide = glm::normalize(Point(spindle - b.center()));
    Vec grip = spindle - Vec(latchSide * .127, 0.);
    Vec pin{d.hinge, spindle.z};
    Vec corner{Point(b.lo), b.hi.z};
    auto leaf = buildDoor(d, 186, Use::House);
    inspect(leaf.panel);
    inspect(leaf.levers);
    inspect(leaf.latch);
    if (d.from)
      hands.emplace(d.hinge.x < b.center().x, d.hinge.y < b.center().y);
    auto released = doorPose(d, .11);
    EXPECT_LT(glm::distance(transform(released.panel, corner), corner), 1.e-5);
    EXPECT_NEAR(transform(released.levers, grip).z - grip.z,
                -.127 * std::sin(.34), 1.e-5);
    EXPECT_LT(glm::distance(transform(released.levers, spindle), spindle),
              1.e-5);
    auto bolt = Vec(leaf.latch.vertices.front().position);
    EXPECT_NEAR(
        glm::dot(Point(transform(released.latch, bolt) - bolt), latchSide),
        -.015, 1.e-5);
    for (unsigned angle = 0; angle <= 90; angle += 10) {
      double progress = Door::travel(angle);
      auto pose = doorPose(d, progress);
      auto expected = Vec(d.rotate(Point(corner), progress), corner.z);
      EXPECT_NEAR(std::abs(d.angle(progress)) * 180. / std::numbers::pi, angle,
                  1.e-9);
      EXPECT_LT(glm::distance(transform(pose.panel, corner), expected), 1.e-5);
      EXPECT_LT(glm::distance(transform(pose.panel, pin), pin), 1.e-5);
      EXPECT_EQ(pose.levers, pose.panel);
      EXPECT_EQ(pose.latch, pose.panel);
    }
    EXPECT_THROW(doorPose(d, NAN), std::invalid_argument);
  }
  EXPECT_EQ(hands.size(), 4u);
}

TEST(HomeDoors, EveryLeverRemainsWithinItsPhysicalEnvelopeWhenDepressed) {
  auto s = generate(survey());
  for (auto &b : s.buildings) {
    auto p = layout(b, s.utilities, std::cref(*s.grid));
    ASSERT_TRUE(p);
    auto state = initial(*p, {});
    for (size_t i = 0; i < p->doors.size(); ++i) {
      auto &d = p->doors[i];
      auto room = std::ranges::find(p->rooms, d.to, &Room::id);
      ASSERT_NE(room, p->rooms.end());
      if (!d.from || room->purpose == Purpose::Bedroom ||
          room->purpose == Purpose::Bath)
        EXPECT_EQ(state.doors[i], 0.);
      if (room->purpose == Purpose::Living)
        EXPECT_EQ(state.doors[i], 1.);
      auto leaf = buildDoor(d, b.designKey(), b.use);
      if (!d.from) {
        inspect(leaf.panel);
        bool glazed = b.use != Use::House && b.use != Use::Apartment;
        EXPECT_EQ(!leaf.glass.indices.empty(), glazed);
        if (glazed)
          inspect(leaf.glass);
      }
      auto bounds = d.bodies()[1];
      for (double release : {0., .06, .11}) {
        auto pose = doorPose(d, release);
        for (auto &v : leaf.levers.vertices) {
          auto point = transform(pose.levers, Vec(v.position));
          ASSERT_LT(
              glm::distance(point, glm::clamp(point, bounds.lo, bounds.hi)),
              .00001)
              << d.id;
        }
      }
    }
  }
}

void aim(Neighborhood &game, const Plan &p, Vec target) {
  Vec delta = p.world(target) - game.eye();
  Intent in;
  in.turn = std::atan2(delta.y, delta.x) - game.session().yaw;
  in.tilt =
      std::atan2(delta.z, glm::length(Point(delta))) - game.session().pitch;
  game.step(in, tick);
}

TEST(HomeDoors, MidSwingSaveRestoresAHalfOpenStopAndAnUnpassableGap) {
  auto r = survey();
  auto s = generate(r);
  auto tmp =
      (std::filesystem::temp_directory_path() / "omg-door-XXXXXX").string();
  ASSERT_NE(mkdtemp(tmp.data()), nullptr);
  auto file = std::filesystem::path(tmp) / "angle";
  Neighborhood game(s, r.config, {}, r.key(), {}, file);
  Tour(game, "hardware").advance(game, 0, 1);
  auto &p = game.residence(game.start()).plan;
  auto &d = p.doors.front();
  auto &state = game.session().homes.at(p.building);
  ASSERT_EQ(game.action().target, Target::Door);
  game.step({.doorNotches = 3}, tick);
  ASSERT_EQ(game.events().size(), 1u);
  EXPECT_EQ(game.events()[0].kind, Kind::Release);
  for (int i = 0; i < 11; ++i)
    game.step({}, tick);
  ASSERT_GT(state.doors.front(), Door::released);
  ASSERT_LT(state.doors.front(), Door::travel(30));
  game.save();
  Neighborhood copy(s, r.config, {}, r.key(), p.building, file);
  auto &other = copy.session().homes.at(p.building);
  EXPECT_EQ(state, other);
  int latch = 0;
  for (int i = 0; i < 60; ++i) {
    game.step({}, tick);
    copy.step({}, tick);
    EXPECT_EQ(state.doors, other.doors);
    for (auto &event : copy.events())
      latch += event.kind == Kind::Latch || event.kind == Kind::Stop;
  }
  EXPECT_EQ(latch, 0);
  ASSERT_EQ(other.doors.front(), Door::travel(30));
  EXPECT_NEAR(d.angle(other.doors.front()), -std::numbers::pi / 6., 1.e-9);
  aim(copy, p, d.closed.center());
  for (int i = 0; i < 60; ++i)
    copy.step({.move = {0, 1}}, tick);
  EXPECT_LT(p.local(copy.session().feet).y, p.thickness + .3);
  EXPECT_NO_THROW(copy.save());
  std::filesystem::remove_all(tmp);
}

TEST(HomeDoors, PoweredDoorbellOnlyRespondsToTheExteriorButton) {
  auto r = survey();
  auto s = generate(r);
  Neighborhood game(s, r.config, {}, r.key());
  Tour(game, "hardware").advance(game, 0, 1);
  auto &p = game.residence(game.start()).plan;
  ASSERT_TRUE(p.powered);
  auto &d = p.doors.front();
  aim(game, p, d.bellPosition());
  ASSERT_EQ(game.action().target, Target::Bell);
  game.step({.use = true}, tick);
  ASSERT_EQ(game.events().size(), 1u);
  EXPECT_EQ(game.events()[0].kind, Kind::Bell);
  EXPECT_EQ(game.events()[0].id, d.id);
  EXPECT_EQ(game.events()[0].location, p.world(d.bellPosition()));
  EXPECT_GT(game.bellPress(p.building), 0.);
  EXPECT_EQ(game.bellPress(0), 0.);
  for (int i = 0; i < 66; ++i) {
    game.step({.use = true}, tick);
    EXPECT_TRUE(game.events().empty());
  }
  EXPECT_EQ(game.session().homes.at(p.building).doors.front(), 0.);
  EXPECT_EQ(game.bellPress(p.building), 0.);
  for (int i = 0; i < 8; ++i)
    game.step({}, tick);
  game.step({.use = true}, tick);
  EXPECT_EQ(game.events().size(), 1u);
  aim(game, p, d.spindle());
  EXPECT_EQ(game.action().target, Target::Door);
}

TEST(HomeDoors, DoorstepLeavesClearanceOnAShortStairLanding) {
  auto r = survey();
  auto s = generate(r);
  // A five metre deep apartment with a rail directly behind the entrance.
  Neighborhood game(s, r.config, {}, r.key(), 14911014775473334151ULL);
  auto &p = game.residence(game.start()).plan;
  ASSERT_FALSE(p.stairs.empty());
  auto &d = p.doors.front();
  bool ajar = false;
  Tour(game, "doorstep").advance(game, 0, 1, [&](const Neighborhood &g) {
    if (g.nearby() == p.building)
      ajar |=
          g.session().homes.at(p.building).doors.front() == Door::travel(30);
  });
  EXPECT_TRUE(ajar);
  EXPECT_EQ(game.room(), d.to);
  EXPECT_EQ(game.session().homes.at(p.building).doors.front(), 0.);
  EXPECT_LT(p.local(game.session().feet).y + bodyRadius,
            p.stairs.front().well.lo.y);
}

TEST(HomeDoors, EnterOperateFromEitherSideAndBackOffOnContact) {
  auto r = survey();
  auto s = generate(r);
  Neighborhood game(s, r.config, {}, r.key());
  Tour t(game, "door");
  auto &p = game.residence(game.start()).plan;
  auto &d = p.doors.front();
  std::vector<Kind> events;
  for (unsigned i = 0; i <= t.ticks(); ++i) {
    t.advance(game, i, t.ticks() + 1);
    for (auto &e : game.events()) {
      EXPECT_EQ(e.id, d.id);
      EXPECT_TRUE(e.entrance);
      events.push_back(e.kind);
    }
  }
  EXPECT_EQ(events, (std::vector{Kind::Release, Kind::Swing, Kind::Stop,
                                 Kind::Swing, Kind::Latch}));
  EXPECT_EQ(game.room(), d.to);
  auto &state = game.session().homes.at(p.building);
  EXPECT_EQ(state.doors.front(), 0.);
  auto x = d.panel().center().x;
  aim(game, p, {x, p.thickness, 1.62});
  for (int i = 0; i < 48; ++i)
    game.step({.move = {0, 1}}, tick);
  ASSERT_NEAR(p.local(game.session().feet).y, .76, .035);
  ASSERT_EQ(game.action().target, Target::Door);
  game.step({.use = true}, tick);
  int hits = 0;
  for (int i = 0; i < 120; ++i) {
    game.step({}, tick);
    for (auto &e : game.events())
      hits += e.kind == Kind::Obstructed;
  }
  EXPECT_EQ(hits, 1);
  EXPECT_GT(state.doors.front(), 0.);
  EXPECT_LT(state.doors.front(), 1.);
  for (int i = 0; i < 96; ++i)
    game.step({.move = {0, i < 45 ? -1. : 0.}}, tick);
  ASSERT_EQ(state.doors.front(), 1.);
  auto pin = d.spindle();
  aim(game, p, Vec{d.rotate(Point(pin), 1.), pin.z});
  EXPECT_EQ(game.action().target, Target::Door);
  aim(game, p, {x, p.thickness, 1.62});
  for (int i = 0; i < 46; ++i)
    game.step({.move = {0, 1}}, tick);
  ASSERT_EQ(game.action().target, Target::Door);
  game.step({.use = true}, tick);
  hits = 0;
  for (int i = 0; i < 120; ++i) {
    game.step({}, tick);
    for (auto &e : game.events())
      hits += e.kind == Kind::Obstructed;
  }
  EXPECT_EQ(hits, 1);
  EXPECT_EQ(state.targetDegrees.front(), Door::full);
  EXPECT_EQ(state.doors.front(), 1.);
}
} // namespace
} // namespace omg::city::home
