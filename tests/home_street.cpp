#include "game/gameplay/home_tour.hpp"
#include "game/runtime/home_scene.hpp"
#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>
#include <set>

namespace omg::city::home {
namespace {
Request streetSurvey() {
  Request r;
  r.config = scenario("plain");
  r.config.world.seed = 74821;
  return r;
}
constexpr Id shop = 6420633451704098691ULL;

TEST(HomeStreet, OnlyTheLeafAndItsHardwareFollowTheSurveyedHinge) {
  auto s = generate(streetSurvey());
  std::set<Use> programs;
  for (auto &b : s.buildings) {
    auto plan = layout(b, s.utilities, std::cref(*s.grid));
    if (!plan)
      continue;
    auto &p = *plan;
    auto &door = p.doors.front();
    auto base = streetShell(p, b, {});
    ASSERT_EQ(base.subsets.size(), 1u);
    ASSERT_EQ(base.indices.size(), base.subsets.front().count);
    programs.insert(b.use);
    for (auto angle : {40u, 90u}) {
      SCOPED_TRACE(testing::Message() << b.id << " opening " << angle);
      StreetState state;
      state.progress = Door::travel(angle);
      auto view = streetShell(p, b, state);
      ASSERT_EQ(view.vertices.size(), base.vertices.size());
      ASSERT_EQ(view.indices, base.indices);
      unsigned changed = 0;
      bool glass = false;
      for (size_t i = 0; i < view.vertices.size(); ++i) {
        auto &v = view.vertices[i];
        auto &original = base.vertices[i];
        if (v.position == original.position)
          continue;
        auto a = p.local(Vec(original.position));
        auto expected = door.rotate(Point(a), state.progress);
        ASSERT_LT(glm::distance(p.world(Vec(expected, a.z)), Vec(v.position)),
                  .0001);
        ASSERT_NEAR(glm::length(v.normal), 1., 1.e-5);
        ASSERT_NEAR(glm::dot(glm::vec3(v.tangent), v.normal), 0., 1.e-5);
        ASSERT_GE(a.x, door.passage().lo.x - .001);
        ASSERT_LE(a.x, door.passage().hi.x + .001);
        glass |= v.metalRough.y < 0.;
        ++changed;
      }
      EXPECT_GE(changed, 24u);
      EXPECT_EQ(glass, !door.hasViewer(b.use));
    }
  }
  EXPECT_TRUE(programs.contains(Use::House));
  EXPECT_TRUE(programs.contains(Use::Shop));
}

TEST(HomeStreet, WindowsLightsAndPorchIrradianceRespectTheAddress) {
  auto s = generate(streetSurvey());
  auto b = std::ranges::find(s.buildings, shop, &Building::id);
  ASSERT_NE(b, s.buildings.end());
  auto plan = layout(*b, s.utilities, std::cref(*s.grid));
  ASSERT_TRUE(plan);
  auto &p = *plan;
  ASSERT_TRUE(p.powered);
  auto on = streetShell(p, *b, {});
  StreetState state;
  state.lights.resize(p.rooms.size(), false);
  state.windows.resize(p.windows.size());
  auto off = streetShell(p, *b, state);
  ASSERT_EQ(on.vertices.size(), off.vertices.size());
  auto shell = buildShell(p, *b, 0);
  auto source = porchBulb(p);
  if (shell.sconce)
    source = glm::mix(source, *shell.sconce, .4);
  size_t illum = 0, glazed = 0;
  for (size_t i = 0; i < off.vertices.size(); ++i) {
    auto &v = off.vertices[i];
    auto &lit = on.vertices[i];
    ASSERT_EQ(v.position, lit.position);
    if (v.metalRough.y < 0.) {
      ASSERT_LT(lit.metalRough.x, -1.f);
      ASSERT_EQ(v.metalRough.x, -1.f);
      ++glazed;
    } else if (v.metalRough.x < -1.f) {
      auto q = p.local(Vec(v.position));
      if (v.metalRough.y < 1.3f) {
        auto depth = -1. - v.metalRough.x;
        auto delta = source - q;
        ASSERT_NEAR(std::sqrt(glm::dot(v.uv, v.uv) + depth * depth),
                    glm::length(delta), .0001);
        if (std::abs(v.normal.z) < .5) {
          ASSERT_NEAR(v.uv.y, delta.z, .0001);
        }
      }
      ++illum;
    }
  }
  EXPECT_GT(illum, 0u);
  EXPECT_GT(glazed, 4u * p.windows.size());
  auto w = std::ranges::find(p.windows, true, &Window::operable);
  ASSERT_NE(w, p.windows.end());
  state.windows[w - p.windows.begin()] = true;
  auto open = streetShell(p, *b, state);
  EXPECT_GT(open.indices.size(), off.indices.size());
  p.powered = false;
  auto disconnected = streetShell(p, *b, {});
  EXPECT_TRUE(std::ranges::all_of(
      disconnected.vertices, [](auto &v) { return v.metalRough.x >= -1.f; }));
  state.lights.pop_back();
  EXPECT_THROW(streetShell(p, *b, state), std::invalid_argument);
  state = {};
  state.progress = NAN;
  EXPECT_THROW(streetShell(p, *b, state), std::invalid_argument);
}

TEST(HomeStreet, DuskPorchStaysLitWhileTheStreetShellFades) {
  auto req = streetSurvey();
  auto s = generate(req);
  Neighborhood game(s, req.config, {}, req.key(), shop, {}, 18.35);
  auto plan = game.residence(shop).plan;
  auto &lot = game.lots().at(shop);
  auto fixture = buildShell(plan, *lot.building, 0).sconce;
  ASSERT_TRUE(fixture);
  ASSERT_TRUE(plan.powered);
  HomeScene scene;
  auto x = plan.doors.front().closed.center().x;
  for (double d : {20.46, 19.41, 18.39, 17.41, 16.48, 15.60, 14.06}) {
    SCOPED_TRACE(d);
    Frame frame;
    auto eye =
        plan.world({x + lot.width * .5 + .70 * d, -std::sqrt(.51) * d, 1.62});
    ASSERT_NEAR(lot.distance(Point(eye)), d, 1.e-6);
    frame.eyeWorld = eye;
    frame.light.direction = game.weather().sun;
    scene.draw(frame, game, 1. / 60.);
    auto power = [&](Vec bulb) {
      for (auto &src : frame.lights)
        if (glm::distance(Vec(src.positionRange), plan.world(bulb)) < .001)
          return src.colorIntensity.w;
      return 0.f;
    };
    // The fading surface already carries its own coverage fraction.
    // Potential contributors behind the facade must not extinguish it.
    EXPECT_GT(power(*fixture), 4.f);
    EXPECT_GT(power(porchBulb(plan)), 6.f);
    EXPECT_LE(frame.lights.size(), 16u);
  }
}

TEST(HomeStreet, CachedDrawTracksARealDoorAfterTheInteriorIsReleased) {
  auto req = streetSurvey();
  auto s = generate(req);
  Neighborhood game(s, req.config, {}, req.key(), shop);
  auto plan = game.residence(shop).plan;
  auto &b = *game.lots().at(shop).building;
  auto expected = streetShell(plan, b, {});
  HomeScene scene;
  auto camera = [&](double distance) {
    Frame frame;
    auto at = plan.world(plan.levels.front().inside.center());
    frame.viewProjection =
        glm::mat4(glm::orthoRH_ZO(-24., 24., -24., 24., .1, 100.) *
                  glm::lookAtRH(at + Vec{0., 0., 50.}, at, Vec{0., 1., 0.}));
    frame.eyeWorld = glm::vec3(
        plan.world({plan.doors.front().closed.center().x, -distance, 1.6}));
    scene.draw(frame, game, 1. / 60.);
    for (auto &draw : frame.draws) {
      auto &bounds = draw.mesh->bounds;
      if (draw.material.model == Material::Model::Standard &&
          bounds.minimum == expected.bounds.minimum &&
          bounds.maximum == expected.bounds.maximum)
        return draw.mesh;
    }
    return std::shared_ptr<const Mesh>{};
  };
  auto closed = camera(27.);
  ASSERT_TRUE(closed);
  EXPECT_EQ(closed, camera(26.));
  EXPECT_FALSE(camera(2.));
  Tour(game, "ajar").advance(game, 0, 1);
  auto &current = game.session().homes.at(shop);
  ASSERT_EQ(current.targetDegrees.front(), 40u);
  auto opened = camera(18.5);
  ASSERT_TRUE(opened);
  EXPECT_NE(opened, closed);
  EXPECT_EQ(camera(29.), opened);
  auto actual = streetShell(
      plan, b, {current.doors.front(), current.lights, current.windows});
  ASSERT_EQ(actual.vertices.size(), opened->vertices.size());
  ASSERT_EQ(closed->vertices.size(), expected.vertices.size());
  for (size_t i = 0; i < actual.vertices.size(); ++i) {
    ASSERT_EQ(actual.vertices[i].position, opened->vertices[i].position);
    ASSERT_EQ(expected.vertices[i].position, closed->vertices[i].position);
  }
}

TEST(HomeStreet, WalkPastTheUnloadRadiusAndReturnThroughTheSameDoor) {
  auto req = streetSurvey();
  auto s = generate(req);
  Neighborhood game(s, req.config, {}, req.key(), shop);
  auto &lot = game.lots().at(shop);
  auto plan = game.residence(shop).plan;
  Tour visit(game, "frontage");
  HomeScene scene;
  bool equipped = false, released = false, returned = false;
  auto before = Point(game.session().feet);
  double farthest = 0.;
  for (unsigned i = 0; i < 41; ++i) {
    visit.advance(game, i, 41, [&](const Neighborhood &g) {
      auto &session = g.session();
      auto feet = Point(session.feet);
      EXPECT_LE(glm::distance(feet, before), 1.82 / Tour::rate + 1.e-7);
      before = feet;
      auto d = lot.distance(feet);
      farthest = std::max(farthest, d);
      if (equipped && d > 14.) {
        auto &state = session.homes.at(shop);
        EXPECT_EQ(state.targetDegrees.front(), 40u);
        EXPECT_NEAR(state.doors.front(), Door::travel(40), 1.e-7);
        EXPECT_GT(glm::dot(glm::normalize(Point(g.facing())),
                           glm::normalize(lot.building->entrance - feet)),
                  .999);
      }
    });
    Frame frame;
    frame.eyeWorld = game.eye();
    frame.light.direction = game.weather().sun;
    scene.draw(frame, game, 1. / 60.);
    auto &home = game.residence(shop);
    if (lot.distance(before) > 25.) {
      EXPECT_TRUE(equipped);
      EXPECT_TRUE(home.rooms.empty());
      released = true;
    } else if (lot.distance(before) < 3.) {
      EXPECT_FALSE(home.rooms.empty());
      equipped = true;
      returned |= released;
    }
  }
  EXPECT_GE(farthest, 27.);
  EXPECT_TRUE(returned);
  EXPECT_EQ(game.room(), plan.doors.front().to);
  EXPECT_EQ(game.session().homes.at(shop).doors.front(), 0.);
}

TEST(HomeStreet, AShortFrontageDoesNotInventARouteThroughAnotherLot) {
  auto req = streetSurvey();
  auto s = generate(req);
  Neighborhood game(s, req.config, {}, req.key(), 16647127773330804827ULL);
  EXPECT_THROW(Tour(game, "frontage"), std::invalid_argument);
  EXPECT_DOUBLE_EQ(game.session().seconds, 0.);
  EXPECT_NO_THROW(Tour(game, "doorstep").advance(game, 0, 1));
  EXPECT_NE(game.room(), 0u);
}
} // namespace
} // namespace omg::city::home
