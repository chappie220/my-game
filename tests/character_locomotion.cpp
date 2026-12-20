#include "engine/physics/character_locomotion.hpp"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>

namespace {
using namespace omg::physics;
namespace r = omg::physics::rigid;
using D = glm::dvec3;
using V = glm::vec3;
using S = LocomotionState;
const r::Gravity field(V(0, 0, -9.81f));
const LocomotionEnvironment dry;
constexpr auto ok = CharacterStepStatus::advanced;
constexpr LocomotionInput run{{1, 0, 0}, Gait::Sprint};
constexpr LocomotionInput jump{.jump = true};

struct Course {
    r::StaticTable scene{r::Grid{D(-64), 128, {1, 1, 1}}, 1};
    std::vector<r::WorldTriangle> mesh;
    void strip(double x, double z, double end, double top) {
        const D a{x, -5, z}, b{end, -5, top}, width{0, 10, 0};
        mesh.push_back({a, b, b + width, mesh.size() + 1});
        mesh.push_back({a, b + width, a + width, mesh.size() + 1});
    }
    void mount() {
        r::PagePair pages(1);
        r::Command cmd = r::Mount{{0, 1}, r::cook({1, 1}, 1, {}, mesh)};
        ASSERT_EQ(r::seal(pages, {1, 1, {&cmd, 1}}), r::Publish::accepted);
        ASSERT_EQ(r::commit(scene, pages, 1), r::Commit::applied);
    }
};

TEST(CharacterLocomotion, HundredLandJumpSlideCyclesAndIllegalRequests) {
    Course course;
    course.strip(-8, 4 * std::sqrt(3.), -4, 0);
    course.strip(-4, 0, 30, 0);
    course.mount();
    auto view = course.scene.view();
    for (int i = 0; i < 100; ++i) {
        SCOPED_TRACE(i);
        const double x = -5 - i * .005;
        CharacterLocomotion player({{x, 0, (-4 - x) * std::sqrt(3.) + .262}});
        auto result = player.step(view, field, dry, jump);
        ASSERT_EQ(result.to, S::Sliding);
        ASSERT_EQ(result.action, Action::rejected);
        for (int t = 0; t < 90 && player.state() == S::Sliding; ++t) {
            const auto prior = player.controller().velocity();
            result = player.step(view, field, dry, {{-1, 0, 0}, Gait::Jog, true});
            ASSERT_EQ(result.status, ok);
            ASSERT_EQ(result.action, Action::rejected);
            if (t < 10)
                ASSERT_LT(player.controller().velocity().z, prior.z);
        }
        ASSERT_EQ(player.state(), S::Grounded);
        result = player.step(view, field, dry, {.climb = true});
        ASSERT_EQ(result.action, Action::rejected);
        ASSERT_EQ(result.rejection, ClimbRejection::noLedge);
        result = player.step(view, field, dry, jump);
        ASSERT_EQ(result.from, S::Grounded);
        ASSERT_EQ(result.to, S::Airborne);
        ASSERT_EQ(result.action, Action::jumped);
        result = player.step(view, field, dry, {.climb = true});
        ASSERT_EQ(result.rejection, ClimbRejection::wrongState);
        ASSERT_EQ(result.to, S::Airborne);
        for (int t = 0; t < 90 && player.state() == S::Airborne; ++t)
            ASSERT_EQ(player.step(view, field, dry, {}).status, ok);
        ASSERT_EQ(player.state(), S::Grounded);
    }
}

TEST(CharacterLocomotion, NaturalEdgeGrantsExactlyConfiguredGraceAndRetainsInertia) {
    Course course;
    course.strip(-12, 0, 0, 0);
    course.mount();
    const auto view = course.scene.view();
    LocomotionConfig c;
    c.coyoteTicks = 4;
    CharacterLocomotion player({{-3, 0, 0}}, c);
    ASSERT_EQ(player.step(view, field, dry, run).to, S::Grounded);
    for (int i = 0; i < 90 && player.state() == S::Grounded; ++i)
        ASSERT_EQ(player.step(view, field, dry, run).status, ok);
    ASSERT_EQ(player.state(), S::Airborne);
    for (unsigned elapsed = 1; elapsed <= c.coyoteTicks + 1; ++elapsed) {
        auto attempt = player;
        const auto press = attempt.step(view, field, dry, jump);
        EXPECT_EQ(press.action, elapsed <= c.coyoteTicks ? Action::jumped : Action::buffered);
        EXPECT_EQ(attempt.controller().velocity().z > 0, elapsed <= c.coyoteTicks);
        const auto speed = player.controller().velocity().x;
        ASSERT_EQ(player.step(view, field, dry, {{-1, 0, 0}}).to, S::Airborne);
        EXPECT_NEAR(player.controller().velocity().x, speed - c.airControl * c.body.fixedDelta, 1.e-4);
        EXPECT_GT(player.controller().velocity().x, 0);
    }
}

TEST(CharacterLocomotion, BufferExpiresOneTickOutsideWindowAndFiresOnLanding) {
    Course course;
    course.strip(-5, 0, 5, 0);
    course.mount();
    const auto view = course.scene.view();
    LocomotionConfig c;
    c.bufferTicks = 4;
    const CharacterPose pose{{0, 0, 1}};
    CharacterLocomotion reference(pose, c);
    unsigned landing{};
    while (reference.state() == S::Airborne && landing < 90) {
        ASSERT_EQ(reference.step(view, field, dry, {}).status, ok);
        ++landing;
    }
    ASSERT_EQ(reference.state(), S::Grounded);
    for (unsigned early = 0; early <= c.bufferTicks + 1; ++early) {
        CharacterLocomotion player(pose, c);
        for (unsigned i = 1; i <= landing; ++i) {
            auto result = player.step(view, field, dry, i + early == landing ? jump :
                                      LocomotionInput{.climb = i == landing && early == 1});
            ASSERT_EQ(result.status, ok);
            if (i < landing)
                ASSERT_EQ(result.to, S::Airborne);
            else {
                const bool buffered = early <= c.bufferTicks;
                EXPECT_EQ(result.action == Action::jumped, buffered);
                EXPECT_FALSE(result.rejection);
                EXPECT_EQ(player.state(), buffered ? S::Airborne : S::Grounded);
                EXPECT_EQ(player.controller().velocity().z > 0, buffered);
                if (buffered)
                    EXPECT_EQ(player.step(view, field, dry, jump).action, Action::buffered);
            }
        }
    }
}

TEST(CharacterLocomotion, GaitSpeedFrictionBrakingAndBoundaries) {
    Course course;
    course.strip(-10, 0, 50, 0);
    course.mount();
    auto view = course.scene.view();
    const LocomotionConfig c;
    for (auto [gait, speed] : {std::pair{Gait::Walk, c.walk}, {Gait::Jog, c.jog},
                               {Gait::Sprint, c.sprint}, {Gait::Crouch, c.crouch}}) {
        CharacterLocomotion p({});
        for (int i = 0; i < 30; ++i)
            ASSERT_EQ(p.step(view, field, dry, {{1, 0, 0}, gait}).status, ok);
        EXPECT_NEAR(p.controller().velocity().x, speed, .0001);
        EXPECT_EQ(p.controller().current().stance == Stance::crouching, gait == Gait::Crouch);
    }
    auto slick = dry;
    slick.friction = [](D, V, std::uint64_t) { return .2f; };
    CharacterLocomotion fast({}), slow({});
    for (int t = 0; t < 10; ++t) {
        ASSERT_EQ(fast.step(view, field, dry, run).status, ok);
        ASSERT_EQ(slow.step(view, field, slick, run).status, ok);
    }
    EXPECT_GT(fast.controller().velocity().x, slow.controller().velocity().x * 4);
    slow = fast;
    for (int t = 0; t < 10; ++t) {
        ASSERT_EQ(fast.step(view, field, dry, {}).status, ok);
        ASSERT_EQ(slow.step(view, field, slick, {}).status, ok);
    }
    EXPECT_EQ(fast.controller().velocity().x, 0);
    EXPECT_GT(slow.controller().velocity().x, 2);
    slick.friction = [](D, V, std::uint64_t) { return -1.f; };
    EXPECT_THROW({ auto result = fast.step(view, field, slick, {}); EXPECT_NE(result.status, ok); },
                 std::invalid_argument);
    constexpr auto nan = std::numeric_limits<float>::quiet_NaN();
    for (auto input : {LocomotionInput{{nan, 0, 0}}, LocomotionInput{.gait = Gait(8)},
                       LocomotionInput{.swimVertical = 2.f}, LocomotionInput{.yaw = nan}})
        EXPECT_THROW({ auto result = fast.step(view, field, dry, input); EXPECT_NE(result.status, ok); },
                     std::invalid_argument);
    auto invalid = c;
    invalid.swimExit = c.swimEnter;
    EXPECT_THROW(CharacterLocomotion({}, invalid), std::invalid_argument);
}

TEST(CharacterLocomotion, ContinuousPaceScalesStrideAndStrokeButKeepsDiveAuthority) {
    Course course;
    course.strip(-10, 0, 50, 0);
    course.mount();
    const auto view = course.scene.view();
    const LocomotionConfig config;
    const auto pool = [](float level) {
        return LocomotionEnvironment{[level](D foot, V up, std::uint64_t) -> WaterResult {
            const float depth = level - float(foot.z);
            return Submerged{1, foot + D(up) * double(depth), up, depth,
                             std::min(1.f, depth / 1.8f), {}, 1000.f};
        }};
    };
    const auto shallow = pool(.45f), deep = pool(4.f);
    for (const float pace : {.65f, 1.375f, 3.25f, 4.8f}) {
        SCOPED_TRACE(pace);
        CharacterLocomotion walker({}), crouched({}), wader({});
        CharacterLocomotion swimmer({{0, 0, 2.65}});
        LocomotionInput input{.move = {1, 0, 0}, .paceSpeed = pace};
        auto low = input;
        low.gait = Gait::Crouch;
        for (int i = 0; i < 170; ++i) {
            ASSERT_EQ(walker.step(view, field, dry, input).to, S::Grounded);
            ASSERT_EQ(crouched.step(view, field, dry, low).to, S::Grounded);
            ASSERT_EQ(wader.step(view, field, shallow, input).to, S::Wading);
            ASSERT_EQ(swimmer.step(view, field, deep, input).to, S::Swimming);
        }
        EXPECT_NEAR(walker.controller().velocity().x, pace, .0001);
        EXPECT_NEAR(crouched.controller().velocity().x, config.crouch * pace / config.jog, .0001);
        EXPECT_NEAR(wader.controller().velocity().x, pace / (1 + config.drag * .25f), .003);
        EXPECT_NEAR(swimmer.controller().velocity().x, config.swimThrust * pace / (config.drag * config.jog), .002);
        input.swimVertical = -1.f;
        for (int i = 0; i < 60; ++i)
            ASSERT_EQ(swimmer.step(view, field, deep, input).to, S::Underwater);
        EXPECT_LT(swimmer.controller().current().foot.z, 2.);
    }
    CharacterLocomotion player({});
    for (float invalid : {.64f, 4.81f, std::numeric_limits<float>::quiet_NaN()})
        EXPECT_THROW({ [[maybe_unused]] auto result = player.step(view, field, dry, {.paceSpeed = invalid}); },
                     std::invalid_argument);
    EXPECT_EQ(player.tick(), 0u);
}

TEST(CharacterLocomotion, CriticalSlopeCannotAlternateOrRearmJump) {
    Course course;
    course.strip(-25, 25, 25, -25);
    course.mount();
    const auto view = course.scene.view();
    CharacterLocomotion player({{0, 0, .261 * std::sqrt(2.) - .26}});
    for (int i = 0; i < 100; ++i) {
        const float tilt = glm::radians(i % 2 ? .08f : -.08f);
        const r::Gravity tilted(V(-std::sin(tilt), 0, -std::cos(tilt)) * 9.81f);
        const auto result = player.step(view, tilted, dry, jump);
        ASSERT_EQ(result.status, ok);
        ASSERT_EQ(result.to, S::Sliding) << i;
        ASSERT_EQ(result.action, Action::rejected);
    }
}
} // namespace
