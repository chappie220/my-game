#include "engine/physics/character_locomotion.hpp"

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
using namespace omg::physics;
namespace r = omg::physics::rigid;
using D = glm::dvec3;
using V = glm::vec3;
using S = LocomotionState;
constexpr auto advanced = CharacterStepStatus::advanced;
constexpr double earth = 6371000.;
const D centre{1.e7, -1.e7, 1.e7};

enum class Basin { ocean, lake, river };

struct WaterSite {
    Basin kind;
    D origin, up, east;
    r::Gravity gravity;
    r::StaticTable table;
    std::vector<r::WorldTriangle> triangles;

    explicit WaterSite(Basin basin)
        : kind(basin), origin(kind == Basin::ocean ? centre + D(earth, 0, 0) : D(1.e7, -1.e7, 2400)),
          up(kind == Basin::ocean ? D(1, 0, 0) : D(0, 0, 1)), east(0, 1, 0),
          gravity(kind == Basin::ocean ? r::Gravity(centre, 9.81f) : r::Gravity(V(-9.81 * up))),
          table(r::Grid{origin - D(64), 128, {1, 1, 1}}, 1) {}

    CharacterPose spawn(double z) const { return {origin + z * up, V(up), V(east)}; }
    double along(D p) const { return glm::dot(p - origin, east); }
    double height(D p) const { return glm::dot(p - origin, up); }

    // All geometry and samples are in world coordinates, with a local tangent
    // strip for the bed. Only the ocean uses radial gravity and radial depth.
    void strip(double x0, double z0, double x1, double z1) {
        const D a = origin + east * x0 + up * z0, b = origin + east * x1 + up * z1;
        const D width = glm::cross(up, east) * 20.;
        triangles.push_back({a - width, b - width, b + width, triangles.size() + 1});
        triangles.push_back({a - width, b + width, a + width, triangles.size() + 1});
    }

    void mount() {
        r::PagePair pages(1);
        r::Command cmd = r::Mount{{0, 1}, r::cook({1, 1}, 1, {origin}, triangles)};
        ASSERT_EQ(r::seal(pages, {1, 1, {&cmd, 1}}), r::Publish::accepted);
        ASSERT_EQ(r::commit(table, pages, 1), r::Commit::applied);
    }

    WaterResult sample(D p, V axis, double level = 0.) const {
        const bool river = kind == Basin::river;
        const D n = kind == Basin::ocean ? glm::normalize(p - centre)
                                         : glm::normalize(up + (river ? .025 : 0.) * east);
        const double depth = kind == Basin::ocean ? earth + level - glm::length(p - centre)
                                                  : level - height(p) - (river ? .025 : 0.) * along(p);
        if (depth <= 0)
            return Dry{};
        const V flow = river ? V(east - .025 * up) : V(0);
        return Submerged{1, p + depth * D(axis), V(n), float(depth), std::min(1.f, float(depth) / 1.8f),
                         flow, 1000.f};
    }
    LocomotionEnvironment environment() const {
        return {[this](D p, V axis, std::uint64_t) { return sample(p, axis); }};
    }
};

void samePose(const CharacterPose &a, const CharacterPose &b) {
    EXPECT_EQ(a.foot, b.foot);
    EXPECT_EQ(a.forward, b.forward);
    EXPECT_EQ(a.up, b.up);
    EXPECT_EQ(a.stance, b.stance);
}

TEST(CharacterLocomotion, OceanLakeAndSlopedRiverFloatDriftAndFreezeTransactionally) {
    for (auto kind : {Basin::ocean, Basin::lake, Basin::river}) {
        SCOPED_TRACE(int(kind));
        WaterSite site(kind);
        site.strip(-30, -6, 30, -6);
        site.mount();
        auto env = site.environment();
        const auto view = site.table.view();
        CharacterLocomotion swimmer(site.spawn(-1.62));
        const auto &body = swimmer.controller();
        for (int i = 0; i < 420; ++i) {
            ASSERT_EQ(swimmer.step(view, site.gravity, env, {}).status, advanced);
            ASSERT_EQ(swimmer.state(), S::Swimming);
            if (kind == Basin::ocean)
                ASSERT_LT(glm::length(D(body.current().up) - glm::normalize(body.current().foot - centre)), 1.e-6);
        }
        const auto p = body.current();
        const auto water = std::get<Submerged>(site.sample(p.foot, p.up));
        EXPECT_NEAR(water.depth, 1.35, .04);
        if (kind == Basin::river) {
            EXPECT_GT(site.along(p.foot), 4.);
            EXPECT_LT(site.height(p.foot), -1.45);
        }

        // A late miss after moving is just as fatal as one at the starting point.
        const LocomotionInput input{.move = V(site.east), .yaw = .03f};
        const auto tick = swimmer.tick();
        const auto velocity = body.velocity();
        const auto support = body.support();
        auto control = swimmer;
        ASSERT_EQ(control.step(view, site.gravity, env, input).status, advanced);
        ASSERT_NE(control.controller().current().foot, p.foot);
        auto missing = env;
        bool late = false;
        missing.water = [&](D pos, V axis, std::uint64_t) -> WaterResult {
            if (late && pos == p.foot)
                return site.sample(pos, axis);
            return Pending{};
        };
        for (int i = 0; i <= 600; ++i) {
            late = i == 600;
            const auto result = swimmer.step(view, site.gravity, missing, input);
            ASSERT_EQ(result.status, CharacterStepStatus::waitingForCoverage) << i;
            ASSERT_EQ(swimmer.tick(), tick);
            ASSERT_EQ(swimmer.state(), S::Swimming);
            ASSERT_EQ(body.velocity(), velocity);
            ASSERT_EQ(body.support(), support);
            samePose(body.previous(), p);
            samePose(body.current(), p);
            for (double alpha : {0., .25, .5, 1.})
                samePose(body.sample(alpha), p);
        }
        ASSERT_EQ(swimmer.step(view, site.gravity, env, input).status, advanced);
        samePose(body.current(), control.controller().current());
        EXPECT_EQ(body.velocity(), control.controller().velocity());
        EXPECT_EQ(swimmer.tick(), tick + 1);
    }
}

TEST(CharacterLocomotion, DiveSwimAgainstBedAndWallThenResurface) {
    for (auto kind : {Basin::ocean, Basin::lake, Basin::river}) {
        SCOPED_TRACE(int(kind));
        WaterSite site(kind);
        site.strip(-20, -3, 20, -3);
        site.strip(2, -3, 2, 1);
        site.mount();
        const auto env = site.environment();
        const auto view = site.table.view();
        CharacterLocomotion swimmer(site.spawn(-1.35));
        const auto &body = swimmer.controller();
        ASSERT_EQ(swimmer.step(view, site.gravity, env, {}).to, S::Swimming);
        for (int i = 0; i < 300; ++i) {
            const LocomotionInput dive{.move = V(site.east), .swimVertical = -1};
            ASSERT_EQ(swimmer.step(view, site.gravity, env, dive).status, advanced);
            ASSERT_EQ(swimmer.state(), S::Underwater);
            ASSERT_GE(site.height(body.current().foot), -3.00001);
            ASSERT_LE(site.along(body.current().foot), 2. - .26 + 1.e-5);
        }
        EXPECT_NEAR(site.height(body.current().foot), -3., .01);
        EXPECT_NEAR(site.along(body.current().foot), 1.74, .01);
        for (int i = 0; i < 240 && swimmer.state() == S::Underwater; ++i)
            ASSERT_EQ(swimmer.step(view, site.gravity, env, {.swimVertical = 1}).status, advanced);
        EXPECT_EQ(swimmer.state(), S::Swimming);
        EXPECT_GT(site.height(body.current().foot), -1.85);
        for (int i = 0; i < 180; ++i) {
            auto step = swimmer.step(view, site.gravity, env, {.swimVertical = 1});
            ASSERT_EQ(step.status, advanced);
            ASSERT_EQ(step.to, S::Swimming);
        }
    }
}

TEST(CharacterLocomotion, WadeDragAndRiverCurrentActOnSupportedFeet) {
    for (auto kind : {Basin::ocean, Basin::lake, Basin::river}) {
        WaterSite site(kind);
        site.strip(-20, -.72, 20, -.72);
        site.mount();
        const auto view = site.table.view();
        auto env = site.environment();
        const LocomotionEnvironment dry;
        CharacterLocomotion shallow(site.spawn(-.72)), runner(site.spawn(-.72));
        for (int i = 0; i < 100; ++i) {
            const LocomotionInput drive{.move = -V(site.east)};
            ASSERT_EQ(shallow.step(view, site.gravity, env, drive).status, advanced);
            ASSERT_EQ(runner.step(view, site.gravity, dry, drive).status, advanced);
            ASSERT_EQ(shallow.state(), S::Wading);
            ASSERT_EQ(shallow.controller().support(), Support::grounded);
        }
        EXPECT_LT(site.along(runner.controller().current().foot), site.along(shallow.controller().current().foot));
        if (kind == Basin::river) {
            CharacterLocomotion rest(site.spawn(-.72));
            for (int i = 0; i < 60; ++i)
                ASSERT_EQ(rest.step(view, site.gravity, env, {}).status, advanced);
            EXPECT_GT(site.along(rest.controller().current().foot), .01);
        }
    }
}

TEST(CharacterLocomotion, SwimUpARealShoreThroughWadingToGrounded) {
    WaterSite site(Basin::lake);
    site.strip(-10, -4.5, 20, 3.);
    site.mount();
    const auto view = site.table.view();
    const auto env = site.environment();
    CharacterLocomotion player(site.spawn(-1.35));
    ASSERT_EQ(player.step(view, site.gravity, env, {}).to, S::Swimming);
    bool waded = false;
    for (int i = 0; i < 600 && player.state() != S::Grounded; ++i) {
        const auto result = player.step(view, site.gravity, env, {.move = V(site.east)});
        ASSERT_EQ(result.status, advanced);
        if (result.to == S::Wading)
            waded = true;
        ASSERT_TRUE(result.to == S::Swimming || result.to == S::Wading || result.to == S::Grounded);
        if (waded)
            ASSERT_NE(result.to, S::Swimming);
    }
    EXPECT_TRUE(waded);
    EXPECT_EQ(player.state(), S::Grounded);
    EXPECT_GE(site.height(player.controller().current().foot), -.04);
}

TEST(CharacterLocomotion, OneHundredWaterStateCyclesRejectLandJumps) {
    WaterSite site(Basin::lake);
    site.strip(-10, 0, 10, 0);
    site.mount();
    const auto view = site.table.view();
    double level = 0;
    LocomotionEnvironment water{[&](D p, V axis, std::uint64_t) { return site.sample(p, axis, level); }};
    for (int i = 0; i < 100; ++i) {
        SCOPED_TRACE(i);
        CharacterLocomotion player(site.spawn(0));
        level = 0;
        ASSERT_EQ(player.step(view, site.gravity, water, {}).to, S::Grounded);
        for (auto [depth, state] : {std::pair{.5, S::Wading}, {1.35, S::Swimming}, {2.2, S::Underwater},
                                   {1.35, S::Swimming}, {.5, S::Wading}, {0., S::Grounded}}) {
            level = depth;
            const auto before = player.state();
            const auto result = player.step(view, site.gravity, water, {});
            ASSERT_EQ(result.status, advanced);
            ASSERT_EQ(result.from, before);
            ASSERT_EQ(result.to, state);
            ASSERT_EQ(player.state(), state);
            if (state != S::Grounded) {
                const auto jump = player.step(view, site.gravity, water, {.jump = true});
                ASSERT_EQ(jump.status, advanced);
                ASSERT_EQ(jump.action, Action::rejected);
                ASSERT_EQ(jump.to, state);
            }
        }
    }
}

TEST(CharacterLocomotion, OscillatingDepthNearEntryThresholdsDoesNotToggleState) {
    WaterSite site(Basin::lake);
    site.strip(-10, 0, 10, 0);
    site.mount();
    const auto view = site.table.view();
    double level = 0;
    LocomotionEnvironment env{[&](D p, V axis, std::uint64_t) { return site.sample(p, axis, level); }};
    CharacterLocomotion player(site.spawn(0));
    ASSERT_EQ(player.step(view, site.gravity, env, {}).to, S::Grounded);
    const LocomotionConfig cfg;
    for (auto [threshold, expected] : {std::pair{cfg.wetEnter, S::Wading}, {cfg.swimEnter, S::Swimming}}) {
        for (int i = 0; i < 120; ++i) {
            level = threshold + (i % 2 == 0 ? .008 : -.008);
            const auto result = player.step(view, site.gravity, env, {});
            ASSERT_EQ(result.status, advanced);
            ASSERT_EQ(result.to, expected) << i;
        }
    }
}

TEST(CharacterLocomotion, RecedingWaterDoesNotSnapGroundJumpBackToBed) {
    WaterSite site(Basin::lake);
    site.strip(-10, 0, 10, 0);
    site.mount();
    const auto view = site.table.view();
    LocomotionEnvironment env{[&](D p, V axis, std::uint64_t) { return site.sample(p, axis, 1.35); }};
    CharacterLocomotion player(site.spawn(.001));
    ASSERT_EQ(player.step(view, site.gravity, env, {}).to, S::Swimming);
    const auto result = player.step(view, site.gravity, {}, {.jump = true});
    EXPECT_EQ(result.action, Action::jumped);
    EXPECT_EQ(result.to, S::Airborne);
    EXPECT_GT(player.controller().velocity().z, 4);
}

TEST(CharacterLocomotion, InvalidWaterSamplesFailAtCallbackBoundary) {
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    WaterSite site(Basin::lake);
    site.strip(-10, -5, 10, -5);
    site.mount();
    const auto view = site.table.view();
    const auto pose = site.spawn(-1.35);
    CharacterLocomotion player(pose);
    for (int i = 0; i < 7; ++i) {
        SCOPED_TRACE(i);
        auto bad = std::get<Submerged>(site.sample(pose.foot, pose.up));
        switch (i) {
        case 0: bad.normal.x = nan; break;
        case 1: bad.flow.y = nan; break;
        case 2: bad.depth = nan; break;
        case 3: bad.density = -1; break;
        case 4: bad.surface.z = nan; break;
        case 5: bad.immersion = 1.2f; break;
        case 6: bad.normal = V(0); break;
        }
        LocomotionEnvironment env{[&](D, V, std::uint64_t) { return WaterResult(bad); }};
        EXPECT_THROW({ [[maybe_unused]] auto result = player.step(view, site.gravity, env, {}); },
                     std::invalid_argument);
        samePose(player.controller().current(), pose);
        EXPECT_EQ(player.tick(), 0u);
    }
}
} // namespace
