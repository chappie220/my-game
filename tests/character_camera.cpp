#include "engine/core/frame_clock.hpp"
#include "game/character/camera.hpp"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
using namespace omg::physics;
namespace r = omg::physics::rigid;
using namespace omg::character;
using D = glm::dvec3;
constexpr double frame = 1. / 240.;
constexpr D base(1.e7, -1.e7, 1.e7);
constexpr CameraConfig config{};

struct Walls {
    std::vector<r::WorldTriangle> triangles;

    void face(D a, D b, D c, D d) {
        triangles.push_back({a, b, c, triangles.size() + 1});
        triangles.push_back({a, c, d, triangles.size() + 1});
    }

    void load(r::StaticTable &table, D origin = {}, unsigned slot = 0) const {
        auto translated = triangles;
        for (auto &t : translated) {
            t.a += origin;
            t.b += origin;
            t.c += origin;
        }
        r::PagePair pages(1);
        const r::Command cmd = r::Mount{{slot, 1}, r::cook({1, 1}, 1, {origin}, translated)};
        ASSERT_EQ(r::seal(pages, {1, 1, {&cmd, 1}}), r::Publish::accepted);
        ASSERT_EQ(r::commit(table, pages, 1), r::Commit::applied);
    }
};

Walls floorAt(double z) {
    Walls w;
    w.face({-7, -7, z}, {7, -7, z}, {7, 7, z}, {-7, 7, z});
    return w;
}

TEST(CharacterPresentation, CameraThousandAbruptTurnsInLowCorridorAndAcrossCoverageBoundary) {
    // An independent clearance oracle for all six faces, including the
    // corner seams. Each trial first extends the full arm in open space.
    constexpr double x = .81, y = .47, roof = 1.3;
    auto corridor = floorAt(0);
    corridor.face({-7, -7, roof}, {-7, 7, roof}, {7, 7, roof}, {7, -7, roof});
    for (double s : {-1., 1.}) {
        corridor.face({s*x,-y,0}, {s*x,y,0}, {s*x,y,roof}, {s*x,-y,roof});
        corridor.face({-x,s*y,0}, {x,s*y,0}, {x,s*y,roof}, {-x,s*y,roof});
    }
    const r::Grid grid{base - D(8), 16, {1, 1, 1}};
    r::StaticTable hall(grid, 1), open(grid, 1);
    corridor.load(hall, base);
    floorAt(-6).load(open, base);
    // Only the cell to the right of the x=-.4 boundary is mounted.
    r::StaticTable edge(r::Grid{base - D(16.4, 8, 8), 16, {2, 1, 1}}, 1);
    Walls right;
    right.face({0,-7,0}, {7,-7,0}, {7,7,0}, {0,7,0});
    right.load(edge, base, 1);
    auto room = hall.view(), sky = open.view(), partial = edge.view();
    CharacterSnapshot snapshot;
    snapshot.current.stance = Stance::crouching;
    double minClearance = 10.;
    for (unsigned i = 0; i < 1000; ++i) {
        SCOPED_TRACE(i);
        snapshot.current.foot =
            base + D(.2 * std::cos(i * .63), .15 * std::sin(i * .28), .001);
        snapshot.previous = snapshot.current;
        CharacterCamera camera;
        const CameraInput back{{1, glm::pi<double>()}, 0, Perspective::third};
        const auto start = camera.update(snapshot, sky, .5, frame, back);
        ASSERT_NEAR(start.arm, config.length, 1.e-7);
        const CameraInput turn{{2, i * 2.39996}, 1.48 * std::sin(i * .43), Perspective::third};
        const auto blocked = camera.update(snapshot, room, .5, frame, turn);
        ASSERT_EQ(blocked.visibility, Visibility::obstructed);
        const D p = blocked.eye - base;
        const double clear = std::min({x - std::abs(p.x), y - std::abs(p.y), p.z, roof - p.z});
        ASSERT_GE(clear, config.radius - 1.e-6);
        minClearance = std::min(minClearance, clear);
        ASSERT_GT(blocked.arm, .01);
        ASSERT_LT(blocked.arm, 1.7);
        const auto extending = camera.update(snapshot, sky, .5, frame, turn);
        ASSERT_GT(extending.arm, blocked.arm);
        ASSERT_LT(extending.arm, config.length);
        const CameraInput returnTurn{{3, 0}, 0, Perspective::third};
        // Verify the arm actually reaches the unknown cell before the switch.
        camera.update(snapshot, sky, .5, frame, returnTurn);
        const auto restored = camera.update(snapshot, sky, .5, frame, returnTurn);
        ASSERT_LT(restored.eye.x - base.x, -.4 + config.radius);
        const auto missing = camera.update(snapshot, partial, .5, frame, returnTurn);
        ASSERT_EQ(missing.visibility, Visibility::pending);
        ASSERT_GE(missing.eye.x - base.x, -.4 + config.radius - 1.e-7);
        ASSERT_LE(missing.arm, snapshot.current.foot.x - base.x + .4 - config.radius + 1.e-7);
    }
    RecordProperty("minimum_clearance_mm", std::to_string(minClearance * 1000));
}

TEST(CharacterPresentation, FirstPersonClearsBeamAndViewSwitchDampsBothDirections) {
    const r::Grid grid{D(-8), 16, {1, 1, 1}};
    r::StaticTable open(grid, 1), low(grid, 1);
    floorAt(0).load(open);
    auto beam = floorAt(0);
    beam.face({-2,-2,1.3}, {-2,2,1.3}, {2,2,1.3}, {2,-2,1.3});
    beam.load(low);
    auto unrestricted = open.view(), restricted = low.view();
    CharacterSnapshot s;
    CharacterCamera camera;
    CameraInput input{{}, 0, Perspective::first};
    auto first = camera.update(s, unrestricted, 1, frame, input);
    EXPECT_NEAR(first.eye.z, config.standingEye, 1.e-7);
    s.current.stance = Stance::crouching;
    for (unsigned i = 0; i < 240; ++i) {
        first = camera.update(s, restricted, (i % 4) / 4., frame, input);
        ASSERT_LE(first.eye.z + config.radius, 1.3 + 1.e-6);
        ASSERT_EQ(first.arm, 0.);
        s.previous = s.current;
    }
    EXPECT_NEAR(first.eye.z, config.crouchingEye, .001);
    s.current.stance = Stance::standing;
    const auto rising = camera.update(s, unrestricted, .5, frame, input);
    EXPECT_GT(rising.eye.z, first.eye.z);
    EXPECT_LT(rising.eye.z, config.standingEye);
    s.previous = s.current;
    input.mode = Perspective::third;
    auto third = camera.update(s, unrestricted, .5, frame, input);
    EXPECT_GT(third.arm, 0.);
    EXPECT_LT(third.arm, config.length);
    for (int i = 0; i < 240; ++i)
        third = camera.update(s, unrestricted, .5, frame, input);
    EXPECT_NEAR(third.arm, config.length, .001);
    input.mode = Perspective::first;
    const auto retract = camera.update(s, unrestricted, .5, frame, input);
    EXPECT_GT(retract.arm, 0.);
    EXPECT_LT(retract.arm, third.arm);
}

TEST(CharacterPresentation, InputVisibleEveryRenderFrameAndConsumedExactlyOnce) {
    r::StaticTable table(r::Grid{base - D(8), 16, {1, 1, 1}}, 1);
    floorAt(0).load(table, base);
    const auto view = table.view();
    const r::Gravity gravity(glm::vec3(0, 0, -9.81f));
    r::World world(1, {1, 1, 3, 1}, {base});
    for (unsigned hz : {120u, 240u}) {
        omg::FrameClock clock;
        CharacterCoupling player(42, {base + D(0, 0, .001)});
        CharacterSnapshot s;
        s.previous = s.current = player.controller().current();
        CharacterCamera camera;
        double yaw = 0, maxError = 0;
        for (unsigned i = 1; i <= 10 * hz; ++i) {
            SCOPED_TRACE(testing::Message() << hz << " Hz frame " << i);
            const auto timing = clock.advance(1. / hz);
            yaw += .023 + .062 * std::cos(.07 * i);
            const double pitch = 1.72 * std::sin(.043 * i);
            const CameraInput input{{i, yaw}, pitch, Perspective::first};
            if (timing.fixedSteps) {
                LocomotionInput move;
                move.yaw = float(yaw - s.consumed.radians);
                const auto tick = player.step(view, world, gravity, {}, move);
                ASSERT_EQ(tick.movement.status, CharacterStepStatus::advanced);
                s = capture(player, tick, world, input.latest);
            }
            const auto actual = camera.update(s, view, timing.alpha, timing.elapsed, input);
            const double p = std::clamp(pitch, -config.maxPitch, config.maxPitch);
            const D target(std::cos(yaw)*std::cos(p), std::sin(yaw)*std::cos(p), std::sin(p));
            const double heading = std::atan2(actual.forward.y, actual.forward.x);
            const double error = std::abs(std::remainder(heading - yaw, glm::two_pi<double>()));
            maxError = std::max(maxError, error);
            ASSERT_LT(error, 1.e-5);
            ASSERT_LT(glm::length(actual.forward - target), 1.e-5);
            ASSERT_NEAR(glm::length(actual.up), 1, 1.e-6);
            ASSERT_NEAR(glm::dot(actual.up, actual.forward), 0, 1.e-6);
        }
        EXPECT_EQ(s.tick, 600u);
        RecordProperty("max_yaw_urad_" + std::to_string(hz), std::to_string(maxError * 1.e6));
    }
}

TEST(CharacterPresentation, CurvedHorizonAtPlanetScaleAndFrozenInterpolation) {
    constexpr double radius = 6371000.;
    // Traverse a polar arc at a non-origin planetary centre.
    const D centre = base - D(0, 0, radius);
    auto pose = [&](double distance) {
        const double a = distance / radius;
        const D up(std::sin(a), 0, std::cos(a));
        return CharacterPose{centre + radius * up, glm::vec3(up),
                             glm::vec3(std::cos(a), 0, -std::sin(a))};
    };
    r::StaticTable table(r::Grid{base - D(128), 256, {1, 1, 1}}, 1);
    floorAt(-6).load(table, base);
    const auto view = table.view();
    CharacterCamera camera;
    CharacterSnapshot s;
    s.current = pose(-50);
    const CameraInput input{{1, .53}, .7, Perspective::first};
    double maxError = 0;
    for (int i = 1; i <= 1000; ++i) {
        s.previous = s.current;
        s.current = pose(-50 + .1 * i);
        ++s.tick;
        for (double a : {0., .25, .5, .75, 1.}) {
            const auto actual = camera.update(s, view, a, frame, input);
            const auto ideal = pose(-50 + .1 * (i - 1 + a));
            const D up(ideal.up), expectedEye = ideal.foot + config.standingEye * up;
            const auto tangent = std::cos(.53) * D(ideal.forward) + std::sin(.53) * D(0, 1, 0);
            const D expectedLook = std::cos(.7) * tangent + std::sin(.7) * up;
            const double error = glm::length(actual.eye - expectedEye);
            ASSERT_LT(error, 1.e-5);
            maxError = std::max(maxError, error);
            ASSERT_LT(glm::length(actual.forward - expectedLook), 1.e-5);
        }
    }
    RecordProperty("max_eye_um", std::to_string(maxError * 1.e6));
    s.previous = s.current;
    const auto frozen = camera.update(s, view, 0, frame, input);
    for (double a : {.25, .5, .75, 1.}) {
        const auto sample = camera.update(s, view, a, frame, input);
        EXPECT_EQ(sample.eye, frozen.eye);
        EXPECT_EQ(sample.forward, frozen.forward);
    }
}

TEST(CharacterPresentation, CabinCameraTransformsExactlyOnceAndInterpolatesVehicleMotion) {
    r::StaticTable table(r::Grid{D(-8), 16, {1, 1, 1}}, 1);
    floorAt(0).load(table);
    const auto view = table.view();
    const D offset(1.1, -.45, .08);
    const D delta(1.4, -.3, .2);
    const auto turn = [](double a) { return glm::mat3_cast(glm::angleAxis(a, D(0, 1, 0))); };
    CharacterSnapshot local;
    local.current.foot = offset;
    local.previous = local.current;
    local.grid = GridFrames{{base, turn(.6)}, {base + delta, turn(.72)}};
    const CameraInput input{{}, 0, Perspective::first};
    CharacterCamera camera;
    for (double a : {0., .25, .5, .75, 1.}) {
        const auto axes = turn(.6 + a * .12);
        const auto actual = camera.update(local, view, a, frame, input);
        const auto expected = base + delta * a + axes * (offset + D(0, 0, config.standingEye));
        ASSERT_LT(glm::length(actual.eye - expected), 1.e-5);
        ASSERT_LT(glm::length(actual.forward - axes[0]), 1.e-6);
        ASSERT_LT(glm::length(actual.up - axes[2]), 1.e-6);
    }
    const auto onboard = camera.update(local, view, 1, frame, input);
    r::StaticTable exterior(r::Grid{base - D(8), 16, {1, 1, 1}}, 1);
    floorAt(-6).load(exterior, base);
    CharacterSnapshot outside;
    const auto axes = turn(.72);
    outside.current = {base + delta + axes * offset, glm::vec3(axes[2]), glm::vec3(axes[0])};
    outside.previous = outside.current;
    const auto ashore = camera.update(outside, exterior.view(), 0, frame, input);
    EXPECT_LT(glm::length(ashore.eye - onboard.eye), 1.e-5);
    EXPECT_LT(glm::length(ashore.forward - onboard.forward), 1.e-6);
}

TEST(CharacterPresentation, InterpolateDeckRotationWithoutDelayingLookOrFollowingRecycledDeck) {
    const r::Grid grid{base - D(8), 16, {1, 1, 1}};
    r::StaticTable table(grid, 1), missing(grid, 1);
    floorAt(-3).load(table, base);
    const auto scene = table.view();
    r::World world(1, {4, 16, 48, 4}, {base});
    const r::Gravity gravity(glm::vec3(0, 0, -9.81f));
    const auto deck = world.create({1, {{r::Box{{3, 3, .5f}}}}, {base - D(0, 0, .5)},
                                    {}, {0, 0, 1.2f}, r::Motion::kinematic});
    CharacterCoupling player(11, {base + D(1, 0, .001)});
    ASSERT_EQ(player.step(scene, world, gravity, {}, {}).support, deck);
    ASSERT_EQ(world.step(gravity, scene).status, r::Status::advanced);
    LocomotionInput turn;
    turn.yaw = .3f;
    const auto result = player.step(scene, world, gravity, {}, turn);
    ASSERT_EQ(result.support, deck);
    const auto s = capture(player, result, world, {1, .3});
    CharacterCamera camera;
    const CameraInput input{{2, .37}, 0, Perspective::first};
    for (const double a : {0., .25, .5, .75, 1.}) {
        const auto look = camera.update(s, scene, a, frame, input).forward;
        EXPECT_NEAR(std::atan2(look.y, look.x), .37 + .02 * a, 1.e-6);
    }
    world.destroy(deck);
    const auto other = world.create({2, {{r::Ball{.5f}}}, {base + D(5, 0, 0)}});
    ASSERT_EQ(other.slot, deck.slot);
    const auto pending = player.step(missing.view(), world, gravity, {}, turn);
    ASSERT_EQ(pending.movement.status, CharacterStepStatus::waitingForCoverage);
    const auto frozen = capture(player, pending, world, s.consumed);
    ASSERT_FALSE(frozen.deck);
    EXPECT_EQ(frozen.appliedYaw, 0);
    EXPECT_EQ(frozen.sample(.25).foot, s.current.foot);
    EXPECT_EQ(camera.update(frozen, scene, .25, frame, input).forward,
              camera.update(frozen, scene, 1, frame, input).forward);
}

TEST(CharacterPresentation, InvalidCameraInputsDoNotAdvanceSequence) {
    r::StaticTable table(r::Grid{D(-8), 16, {1, 1, 1}}, 1);
    floorAt(0).load(table);
    const auto view = table.view();
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    auto invalid = config;
    invalid.radius = 0;
    EXPECT_THROW({ CharacterCamera rejected{invalid}; }, std::invalid_argument);
    invalid = config;
    invalid.response = nan;
    EXPECT_THROW({ CharacterCamera rejected{invalid}; }, std::invalid_argument);
    CharacterCamera camera;
    CharacterSnapshot s;
    const CameraInput first{{2, .25}, .01, Perspective::first};
    camera.update(s, view, 1, frame, first);
    const CameraInput next{{3, .5}, .02, Perspective::first};
    EXPECT_THROW(camera.update(s, view, nan, frame, next), std::invalid_argument);
    EXPECT_THROW(camera.update(s, view, -1, frame, next), std::invalid_argument);
    EXPECT_THROW(camera.update(s, view, 1, nan, next), std::invalid_argument);
    EXPECT_THROW(camera.update(s, view, 1, -frame, next), std::invalid_argument);
    EXPECT_THROW(camera.update(s, view, 1, frame, {{3, nan}, 0, Perspective::first}), std::invalid_argument);
    EXPECT_THROW(camera.update(s, view, 1, frame, {{3, .5}, nan, Perspective::first}), std::invalid_argument);
    EXPECT_THROW(camera.update(s, view, 1, frame, {{1, 0}, 0, Perspective::first}), std::invalid_argument);
    EXPECT_THROW(camera.update(s, view, 1, frame, {{2, .5}, 0, Perspective::first}), std::invalid_argument);
    EXPECT_NO_THROW(camera.update(s, view, 1, frame, first));
    EXPECT_NO_THROW(camera.update(s, view, 1, frame, next));
}
} // namespace
