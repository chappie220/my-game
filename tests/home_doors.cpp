#include "game/gameplay/home_tour.hpp"
#include "game/runtime/door_audio.hpp"
#include "game/runtime/home_door.hpp"
#include "game/runtime/home_scene.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <glm/gtc/matrix_transform.hpp>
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

TEST(HomeDoors, MirroredVeneerUsesTheSameMetricAxesOnBothFaces) {
  auto req = survey();
  auto s = generate(req);
  Neighborhood game(s, req.config, {}, req.key());
  auto &d = game.residence(game.start()).plan.doors.front();
  // Same three-panel design and stain. Only the cut along the grain varies.
  auto one = buildDoor(d, 0, Use::House);
  auto two = buildDoor(d, 3u << 15, Use::House);
  auto &mesh = one.panel;
  ASSERT_EQ(mesh.indices, two.panel.indices);
  ASSERT_EQ(mesh.vertices.size(), two.panel.vertices.size());
  unsigned mirrored = 0, front = 0, back = 0;
  for (size_t i = 0; i < mesh.indices.size(); ++i) {
    auto j = mesh.indices[i];
    auto &v = mesh.vertices[j], &other = two.panel.vertices[j];
    ASSERT_EQ(v.position, other.position);
    if (v.metalRough.x != finish(Finish::Walnut, 1.f).x)
      continue;
    ASSERT_EQ(v.uv.x, other.uv.x);
    ASSERT_NEAR(other.uv.y - v.uv.y, .024f, 1.e-6f);
    auto &next = mesh.vertices[mesh.indices[3 * (i / 3) + (i + 1) % 3]];
    auto t = glm::vec3(v.tangent);
    auto b = glm::cross(v.normal, t) * v.tangent.w;
    auto edge = next.position - v.position;
    ASSERT_NEAR(glm::dot(t, edge), next.uv.x - v.uv.x, 2.e-6f);
    ASSERT_NEAR(glm::dot(b, edge), next.uv.y - v.uv.y, 2.e-6f);
    mirrored += v.tangent.w < 0.;
    front += v.normal.y < -.99f;
    back += v.normal.y > .99f;
  }
  EXPECT_GT(mirrored, 0u);
  EXPECT_GT(front, 0u);
  EXPECT_GT(back, 0u);
}

TEST(HomeDoors, OnlyEdgesFacingARecessUseTheMouldingFinish) {
  auto r = survey();
  auto s = generate(r);
  Neighborhood game(s, r.config, {}, r.key());
  for (auto &door : game.residence(game.start()).plan.doors) {
    auto bounds = door.panel();
    unsigned width = door.from ? 1 : 0, depth = 1 - width;
    for (Id design : {0, 1}) {
      bool paint = door.from || design == 1;
      auto stock = finish(paint ? Finish::Lacquer : Finish::Walnut, 1.f).x;
      auto cut =
          finish(paint ? Finish::LacquerMoulding : Finish::WalnutMoulding, 1.f)
              .x;
      auto leaf = buildDoor(door, design, Use::House);
      auto &mesh = leaf.panel;
      unsigned inner = 0, outer = 0;
      // Slice the posts across the top panels and the rails through one
      // off-centre field. Only structural members span the full thickness.
      for (size_t i = 0; i < mesh.indices.size(); i += 3) {
        auto &v = mesh.vertices[mesh.indices[i]];
        auto vertical = std::abs(v.normal[width]) > .99f;
        if (!vertical && std::abs(v.normal.z) < .99f)
          continue;
        auto lo = Vec(v.position), hi = lo;
        for (unsigned j = 1; j < 3; ++j) {
          Vec p = mesh.vertices[mesh.indices[i + j]].position;
          lo = glm::min(lo, p);
          hi = glm::max(hi, p);
        }
        unsigned along = vertical ? 2 : width, across = vertical ? width : 2;
        double sample =
            vertical ? bounds.lo.z + 1.3 : bounds.center()[width] + .15;
        if (hi[depth] - lo[depth] < bounds.size()[depth] - .0001 ||
            sample <= lo[along] || sample >= hi[along])
          continue;
        bool exposed = lo[across] < bounds.lo[across] + .0001 ||
                       hi[across] > bounds.hi[across] - .0001;
        EXPECT_EQ(v.metalRough.x, exposed ? stock : cut);
        if (exposed)
          ++outer;
        else
          ++inner;
      }
      EXPECT_GE(inner, 12u);
      EXPECT_GE(outer, 8u);
    }
  }
}

TEST(HomeDoors, BothFacesCloseEveryBevelAtTheSameCourseHeight) {
  auto r = survey();
  auto s = generate(r);
  Neighborhood game(s, r.config, {}, r.key());
  auto door = game.residence(game.start()).plan.doors.front();
  const auto type = finish(Finish::BevelledWood, 1.f).x;
  // The 240 mm stock is cut to the aperture, including a short lintel.
  for (double height : {2.08, 2.38}) {
    door.closed.hi.z = door.closed.lo.z + height;
    auto bounds = door.panel();
    auto pitch = bounds.size().z / 9.;
    auto leaf = buildDoor(door, 2, Use::House);
    inspect(leaf.panel);
    std::array<std::array<unsigned, 10>, 2> joints{};
    for (auto &v : leaf.panel.vertices) {
      if (std::round(v.metalRough.x) != type)
        continue;
      ASSERT_NEAR(type - v.metalRough.x, pitch, 2.e-6);
      auto face = v.normal.y > 0.f;
      ASSERT_NEAR(v.normal.y, face ? 1. : -1., 1.e-6);
      ASSERT_NEAR(v.tangent.z, -v.normal.y, 1.e-6);
      double across = v.uv.x;
      double depth =
          face ? bounds.hi.y - v.position.y : v.position.y - bounds.lo.y;
      double distance = std::min(across, pitch - across);
      if (distance < .00001) {
        ASSERT_NEAR(depth, .00175, 2.e-6);
        auto row = (v.position.z - bounds.lo.z) / pitch;
        auto k = std::lround(row);
        ASSERT_NEAR(row, k, 1.e-5);
        ASSERT_GE(k, 0);
        ASSERT_LE(k, 9);
        ++joints[face][k];
      } else {
        ASSERT_NEAR(distance, .0035, 2.e-6);
        ASSERT_NEAR(depth, 0., 2.e-6);
      }
    }
    for (const auto &face : joints) {
      // An outside edge has two ends, an internal one meets its neighbour.
      EXPECT_EQ(face.front(), 2u);
      EXPECT_EQ(face.back(), 2u);
      for (size_t k = 1; k + 1 < face.size(); ++k)
        EXPECT_EQ(face[k], 4u);
    }
  }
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
          room->purpose == Purpose::Bath) {
        EXPECT_EQ(state.doors[i], 0.);
      }
      if (room->purpose == Purpose::Living) {
        EXPECT_EQ(state.doors[i], 1.);
      }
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

TEST(HomeDoors, LockDrivesASeparateKnobAndPreventsLeverOrWheelTravel) {
  auto r = survey();
  auto s = generate(r);
  Neighborhood game(s, r.config, {}, r.key(), 16419026036488439445ULL);
  auto &p = game.residence(game.start()).plan;
  auto &d = p.doors.front();
  std::vector<Kind> sounds;
  auto capture = [&](const Neighborhood &g) {
    for (auto &e : g.events())
      if (e.kind == Kind::Lock || e.kind == Kind::Unlock ||
          e.kind == Kind::Rattle)
        sounds.push_back(e.kind);
    if (!g.room()) {
      EXPECT_FALSE(g.canTurnBolt(g.action()));
    }
  };
  Tour(game, "locked").advance(game, 0, 1, capture);
  auto &state = game.session().homes.at(p.building);
  ASSERT_TRUE(state.locked());
  ASSERT_EQ(state.deadbolt, 1.);
  ASSERT_TRUE(game.canTurnBolt(game.action()));
  auto leaf = buildDoor(d, 0, Use::House);
  inspect(leaf.thumbturn);
  inspect(leaf.deadbolt);
  auto locked = doorPose(d, 0., state.deadbolt);
  auto loose = doorPose(d, 0.);
  auto press = doorPose(d, 0., 1., 1.);
  auto cylinder = d.cylinder();
  auto end = cylinder + Vec(.02, 0., 0.);
  EXPECT_NEAR(transform(locked.thumbturn, end).z, cylinder.z - .02, 1.e-6);
  EXPECT_EQ(locked.thumbturn, press.thumbturn);
  EXPECT_EQ(locked.latch, press.latch);
  EXPECT_EQ(locked.deadbolt, press.deadbolt);
  EXPECT_NE(locked.levers, press.levers);
  EXPECT_NEAR(glm::length(Vec(locked.deadbolt[3] - loose.deadbolt[3])), .021,
              1.e-6);
  EXPECT_THROW(doorPose(d, .22, .66), std::invalid_argument);
  for (int i = 0; i < 9; ++i) {
    game.step({.use = i == 0, .doorNotches = 3}, tick);
    capture(game);
    if (i == 2) {
      EXPECT_GT(game.rattle(p.building), .8);
    }
    EXPECT_EQ(state.doors.front(), 0.);
    EXPECT_EQ(state.targetDegrees.front(), 0u);
  }
  game.step({.use = true, .bolt = true}, tick);
  EXPECT_LT(state.deadbolt, 1.);
  EXPECT_TRUE(state.locked());
  EXPECT_EQ(state.targetDegrees.front(), 0u);
  for (int i = 0; i < 24; ++i) {
    game.step({}, tick);
    capture(game);
  }
  EXPECT_EQ(sounds, (std::vector{Kind::Lock, Kind::Rattle, Kind::Unlock}));
  EXPECT_FALSE(state.locked());
  ASSERT_TRUE(game.use());
  EXPECT_FALSE(game.turnBolt());
  EXPECT_EQ(state.targetDegrees.front(), 90u);
}

TEST(HomeDoors, ViewerFollowsTheClosedResidentialEntryWithoutMovingTheBody) {
  auto r = survey();
  auto s = generate(r);
  Neighborhood game(s, r.config, {}, r.key(), 16419026036488439445ULL);
  auto &p = game.residence(game.start()).plan;
  auto &d = p.doors.front();
  ASSERT_TRUE(d.hasViewer(Use::House));
  ASSERT_TRUE(d.hasViewer(Use::Apartment));
  auto off = 0u, held = 0u;
  Tour(game, "peephole").advance(game, 0, 1, [&](const Neighborhood &g) {
    auto state = g.session().homes.find(p.building);
    if (!g.room() || state == g.session().homes.end() ||
        state->second.targetDegrees[0] || state->second.doors[0]) {
      ++off;
      EXPECT_FALSE(g.viewer());
    }
    held += g.peering() == 1.;
  });
  EXPECT_GT(off, 100u);
  EXPECT_GT(held, 60u);
  auto &state = game.session().homes.at(p.building);
  auto view = game.viewer();
  ASSERT_TRUE(view);
  EXPECT_LT(glm::distance(p.local(view->eyepiece), d.eyepiece()), 1.e-7);
  EXPECT_LT(p.local(view->lens).y, d.panel().lo.y);
  EXPECT_LT(glm::distance(view->direction, Vec(-p.y, 0.)), 1.e-7);
  auto start = game.session().feet;
  auto yaw = game.session().yaw;
  EXPECT_FALSE(game.use());
  for (int i = 0; i < 30; ++i)
    game.step({.move = {0., 1.}, .turn = .13, .use = true, .lookThrough = true},
              tick);
  EXPECT_EQ(game.peering(), 1.);
  EXPECT_EQ(game.session().feet, start);
  EXPECT_EQ(game.session().yaw, yaw);
  EXPECT_EQ(state.targetDegrees.front(), 0u);
  game.step({}, tick);
  EXPECT_LT(game.peering(), 1.);
  EXPECT_GT(game.peering(), 0.);
  for (int i = 0; i < 24; ++i)
    game.step({}, tick);
  EXPECT_EQ(game.peering(), 0.);
  game.step({.turn = 1.8, .lookThrough = false}, tick);
  EXPECT_FALSE(game.viewer());
  aim(game, p, d.eyepiece());
  ASSERT_TRUE(game.viewer());
  ASSERT_TRUE(game.use());
  EXPECT_FALSE(game.viewer());
  game.step({.lookThrough = true}, tick);
  EXPECT_EQ(game.peering(), 0.);
  Neighborhood shop(s, r.config, {}, r.key(), 6420633451704098691ULL);
  EXPECT_THROW(Tour(shop, "peephole"), std::invalid_argument);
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

TEST(HomeDoors, PorchAndHallCastFromTheActualMovingSlab) {
  auto r = survey();
  auto s = generate(r);
  Neighborhood game(s, r.config, {}, r.key(), 16419026036488439445ULL, {}, 21.);
  Tour(game, "hardware").advance(game, 0, 1);
  auto &plan = game.residence(game.start()).plan;
  auto &d = plan.doors.front();
  auto target = plan.world(d.panel().center());
  Frame frame;
  HomeScene scene;
  frame.viewProjection = glm::mat4(
      glm::orthoRH_ZO(-10., 10., -10., 10., .1, 100.) *
      glm::lookAtRH(target + Vec(0., 0., 36.), target, Vec(0., 1., 0.)));
  frame.eyeWorld = glm::vec3(game.eye());
  frame.light.direction = glm::vec3(game.weather().sun);
  for (int degrees : {0, 40, 90, 0}) {
    if (degrees ||
        game.session().homes.at(plan.building).targetDegrees.front()) {
      auto &state = game.session().homes.at(plan.building);
      int delta = degrees - int(state.targetDegrees.front());
      game.step({.doorNotches = delta / 10}, tick);
      for (int i = 0; i < 65; ++i)
        game.step({}, tick);
    }
    frame.draws.clear();
    scene.draw(frame, game, tick);
    ASSERT_EQ(frame.lights.size(), frame.volumes.size());
    auto slab = d.panel();
    Point a(slab.lo.x, slab.center().y), b(slab.hi.x, slab.center().y);
    double phase = Door::travel(unsigned(degrees));
    EXPECT_EQ(game.session().homes.at(plan.building).doors.front(), phase);
    unsigned porch = 0, hall = 0;
    for (size_t k = 0; k < frame.volumes.size(); ++k) {
      auto &v = frame.volumes[k];
      if (std::abs(v.doorway.w) < .1f)
        continue;
      auto center = plan.local(Vec(frame.lights[k].positionRange));
      Point aperture = Point(center) + Point(v.doorway);
      if (glm::distance(aperture, Point(d.closed.center().x,
                                        plan.thickness * .5)) > .0001)
        continue;
      porch += v.doorway.w > 0;
      hall += v.doorway.w < 0;
      EXPECT_NEAR(std::abs(v.doorway.w) * 2., d.passage().size().x, 1.e-6);
      EXPECT_NEAR(v.reveal.x + center.z, 0., 1.e-4);
      EXPECT_NEAR(v.reveal.y + center.z, d.passage().hi.z, 1.e-4);
      EXPECT_EQ(v.reveal.w, 0.f);
      EXPECT_LT(
          glm::distance(Point(v.leaf) + Point(center), d.rotate(a, phase)),
          .0001);
      EXPECT_LT(glm::distance(Point(v.leaf.z, v.leaf.w) + Point(center),
                              d.rotate(b, phase)),
                .0001);
    }
    EXPECT_EQ(porch, 2u);
    EXPECT_GE(hall, 1u);
  }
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
