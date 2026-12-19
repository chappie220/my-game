#include "engine/core/frame_clock.hpp"
#include "engine/memory/counting_resource.hpp"
#include "engine/physics/sphere_island.hpp"
#include <algorithm>
#include <array>
#include <gtest/gtest.h>
#include <limits>

namespace {
using namespace omg::physics;
constexpr Plane floorPlane{{0, 0, 0}, {0, 0, 1}};
constexpr Material rough{.6f, .4f, 0};
const auto ready = [](const Sweep &) { return Coverage::ready; };
const Environment earth{[](glm::dvec3) { return glm::vec3(0, 0, -9.81f); }, ready};
const Environment vacuum{[](glm::dvec3) { return glm::vec3(0); }, ready};

TEST(Physics, FixedClockFreeFallAndInterpolation) {
    Sphere ball{1, {{0, 0, 10}}, .5f, 1};
    SphereIsland island({&ball, 1}, floorPlane, rough);
    omg::FrameClock clock(SphereIsland::fixedDelta);
    for (int i = 0; i < 120; ++i) {
        const auto timing = clock.advance(SphereIsland::fixedDelta / 2);
        for (unsigned j = 0; j < timing.fixedSteps; ++j)
            ASSERT_EQ(island.step(earth).status, StepStatus::advanced);
    }
    const auto timing = clock.advance(SphereIsland::fixedDelta / 2);
    const auto z = [](double n) { return 10. - 9.81 * n * (n + 1) / (2 * 240 * 240); };
    EXPECT_NEAR(island.sample(0, timing.alpha).center.z, .5 * (z(236) + z(240)), 2.e-5);
    EXPECT_NEAR(island.velocity(0).z, -9.81, 2.e-5);
    clock.setPaused(true);
    EXPECT_EQ(clock.advance(1.).fixedSteps, 0u);
}

TEST(Physics, PlanetGravityAndSmallDisplacement) {
    Sphere ball{1, {{1.e7 + .5, 0, 0}}, .5f, 1, {0, .006f, 0}};
    SphereIsland island({&ball, 1}, {{1.e7, 0, 0}, {1, 0, 0}}, {0, 0, 0});
    const Environment radial{[](glm::dvec3 p) { return glm::vec3(-9.81 * glm::normalize(p)); }, ready};
    for (int i = 0; i < 60; ++i)
        ASSERT_EQ(island.step(radial).status, StepStatus::advanced);
    EXPECT_NEAR(island.sample(0, 1).center.x, 1.e7 + .5, 1.e-6);
    EXPECT_NEAR(island.sample(0, 1).center.y, .006, 1.e-7);
}

TEST(Physics, StableStackTranslationReverseOrderAndScratchReuse) {
    std::array<Sphere, 8> bodies;
    for (unsigned i = 0; i < bodies.size(); ++i)
        bodies[i] = {i + 1, {{0, 0, i + .5}}, .5f, 1};
    omg::CountingResource r;
    SphereIsland local(bodies, floorPlane, rough, r);
    std::ranges::reverse(bodies);
    for (auto &b : bodies)
        b.pose.center.z += 1.e7;
    SphereIsland far(bodies, {{0, 0, 1.e7}, {0, 0, 1}}, rough, r);
    const auto allocations = r.allocations();
    double peakDepth = 0, peakSpeed = 0, peakError = 0;
    for (int tick = 0; tick < 3600; ++tick) {
        const auto stats = local.step(earth);
        ASSERT_EQ(stats.status, StepStatus::advanced);
        ASSERT_EQ(far.step(earth).status, StepStatus::advanced);
        if (tick >= 600) {
            ASSERT_EQ(stats.warmStarts, 32u);
            double below = -.5;
            for (unsigned i = 0; i < bodies.size(); ++i) {
                const auto z = local.sample(i, 1).center.z;
                peakError = std::max(peakError, std::abs(far.sample(i, 1).center.z - 1.e7 - z));
                peakDepth = std::max(peakDepth, 1. - (z - below));
                peakSpeed = std::max(peakSpeed, double(glm::length(local.velocity(i))));
                below = z;
            }
        }
    }
    EXPECT_EQ(r.allocations(), allocations);
    EXPECT_LT(peakDepth, .0005);
    EXPECT_LT(peakSpeed, .002);
    EXPECT_LT(peakError, .00001);
    RecordProperty("depth_um", std::to_string(peakDepth * 1.e6));
    RecordProperty("speed_mm_s", std::to_string(peakSpeed * 1000));
    RecordProperty("translation_um", std::to_string(peakError * 1.e6));
}

TEST(Physics, ElasticPairConservesMomentumAndIsOrderIndependent) {
    std::array balls{Sphere{20, {{0, 0, 5}}, .5f, 1, {3, 0, 0}},
                     Sphere{10, {{1, 0, 5}}, .5f, 2}};
    SphereIsland a(balls, floorPlane, {0, 0, 1});
    std::ranges::reverse(balls);
    SphereIsland b(balls, floorPlane, {0, 0, 1});
    ASSERT_EQ(a.step(vacuum).status, StepStatus::advanced);
    ASSERT_EQ(b.step(vacuum).status, StepStatus::advanced);
    EXPECT_EQ(a.ids()[0], 10u);
    EXPECT_NEAR(a.velocity(0).x, 2.f, 1.e-5f);
    EXPECT_NEAR(a.velocity(1).x, -1.f, 1.e-5f);
    for (unsigned i = 0; i < 2; ++i) {
        EXPECT_EQ(a.velocity(i), b.velocity(i));
        EXPECT_EQ(a.sample(i, 1).center, b.sample(i, 1).center);
    }
}

TEST(Physics, InitialOverlapSettlesWithoutBounce) {
    Sphere ball{1, {{0, 0, .49}}, .5f, 1};
    SphereIsland island({&ball, 1}, floorPlane, rough);
    for (int i = 0; i < 120; ++i) {
        ASSERT_EQ(island.step(earth).status, StepStatus::advanced);
        EXPECT_LE(island.sample(0, 1).center.z, .500001);
    }
    EXPECT_NEAR(island.sample(0, 1).center.z, .5, .00001);
}

TEST(Physics, PlaneImpactSplitsFlightAndChecksBothLegs) {
    Sphere ball{1, {{0, 0, .54}}, .5f, 1, {0, 0, -12}};
    SphereIsland stop({&ball, 1}, floorPlane, rough);
    ASSERT_EQ(stop.step(vacuum).status, StepStatus::advanced);
    EXPECT_NEAR(stop.sample(0, 1).center.z, .5, 1.e-7);
    EXPECT_NEAR(stop.velocity(0).z, 0, 1.e-6);
    SphereIsland bounce({&ball, 1}, floorPlane, {0, 0, 1});
    for (const bool inbound : {true, false}) {
        const Environment missing{vacuum.gravity, [inbound](const Sweep &s) {
            return (inbound ? s.end : s.start).z < .500001 ? Coverage::pending : Coverage::ready;
        }};
        EXPECT_EQ(bounce.step(missing).status, StepStatus::waitingForCoverage);
        EXPECT_EQ(bounce.sample(0, 1).center, ball.pose.center);
        EXPECT_EQ(bounce.velocity(0), ball.velocity);
    }
    ASSERT_EQ(bounce.step(vacuum).status, StepStatus::advanced);
    EXPECT_NEAR(bounce.sample(0, 1).center.z, .66, 1.e-7);
    EXPECT_NEAR(bounce.velocity(0).z, 12, 1.e-6);
}

TEST(Physics, FallingSphereSettlesAndDampingReducesMotion) {
    Sphere ball{1, {{0, 0, 1.5}}, .5f, 1};
    SphereIsland drop({&ball, 1}, floorPlane, rough);
    for (int i = 0; i < 240; ++i) {
        ASSERT_EQ(drop.step(earth).status, StepStatus::advanced);
        EXPECT_GE(drop.sample(0, 1).center.z, .5 - 1.e-6);
    }
    EXPECT_NEAR(drop.sample(0, 1).center.z, .5, .0001);
    EXPECT_NEAR(drop.velocity(0).z, 0, .001);
    ball.velocity.x = 1;
    ball.spin.z = 2;
    SphereIsland damped({&ball, 1}, floorPlane, {0, 0, 0, 1, 2});
    ASSERT_EQ(damped.step(vacuum).status, StepStatus::advanced);
    EXPECT_NEAR(damped.velocity(0).x, std::pow(1. + 1. / 240, -4), 1.e-6);
    EXPECT_NEAR(damped.spin(0).z, 2 * std::pow(1. + 2. / 240, -4), 1.e-6);
}

TEST(Physics, SlidingAndRollingUseDifferentFrictionLimits) {
    Sphere ball{1, {{0, 0, .5}}, .5f, 1, {1, 0, 0}};
    SphereIsland slide({&ball, 1}, floorPlane, rough);
    ASSERT_EQ(slide.step(earth).status, StepStatus::advanced);
    EXPECT_NEAR(slide.velocity(0).x, 1. - .4 * 9.81 / 60., 1.e-6);
    EXPECT_NEAR(slide.spin(0).y, 5. * .4 * 9.81 / 60., 1.e-6);
    EXPECT_GT(slide.sample(0, .5).rotation.y, 0);
    ball.velocity.x = .01f;
    SphereIsland roll({&ball, 1}, floorPlane, rough);
    ASSERT_EQ(roll.step(earth).status, StepStatus::advanced);
    EXPECT_NEAR(roll.velocity(0).x, .5f * roll.spin(0).y, 1.e-6);
    EXPECT_NEAR(roll.velocity(0).x, .01 * 5. / 7., 1.e-6);
}

TEST(Physics, MissingNeighbourRollsBackEntireIslandAndResumesOnce) {
    std::array balls{Sphere{1, {{0, 0, .5}}, .5f, 1}, Sphere{2, {{3.48, 0, 2}}, .5f, 1, {.75f, 0, 0}}};
    SphereIsland island(balls, floorPlane, rough), reference(balls, floorPlane, rough);
    const Environment partial{earth.gravity, [](const Sweep &s) {
        return std::max(s.start.x, s.end.x) + s.radius >= 4. ? Coverage::pending : Coverage::ready;
    }};
    ASSERT_EQ(island.step(partial).status, StepStatus::advanced);
    ASSERT_EQ(reference.step(earth).status, StepStatus::advanced);
    for (int i = 0; i < 600; ++i) {
        ASSERT_EQ(island.step(partial).status, StepStatus::waitingForCoverage);
        for (unsigned j = 0; j < 2; ++j) {
            EXPECT_EQ(island.sample(j, .25).center, reference.sample(j, 1).center);
            EXPECT_EQ(island.velocity(j), reference.velocity(j));
        }
    }
    EXPECT_EQ(island.step(earth).warmStarts, reference.step(earth).warmStarts);
    for (unsigned j = 0; j < 2; ++j)
        EXPECT_EQ(island.sample(j, 1).center, reference.sample(j, 1).center);
}

TEST(Physics, RejectsBrokenProducerContracts) {
    Sphere ball{1, {{0, 0, .5}}, .5f, 1};
    SphereIsland valid({&ball, 1}, floorPlane, rough);
    EXPECT_THROW(valid.velocity(std::numeric_limits<std::size_t>::max()), std::out_of_range);
    const Environment broken{[](glm::dvec3) {
        return glm::vec3(std::numeric_limits<float>::quiet_NaN());
    }, ready};
    EXPECT_THROW({ [[maybe_unused]] auto result = valid.step(broken); }, std::domain_error);
    EXPECT_EQ(valid.sample(0, 1).center, ball.pose.center);
    std::array duplicate{ball, ball};
    EXPECT_THROW(SphereIsland(duplicate, floorPlane, rough), std::invalid_argument);
    ball.mass = 0;
    EXPECT_THROW(SphereIsland({&ball, 1}, floorPlane, rough), std::invalid_argument);
    ball.mass = 1;
    ball.radius = -1;
    EXPECT_THROW(SphereIsland({&ball, 1}, floorPlane, rough), std::invalid_argument);
    ball.radius = .5f;
    ball.pose.center.x = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(SphereIsland({&ball, 1}, floorPlane, rough), std::invalid_argument);
    duplicate[1].id = 2;
    SphereIsland coincident(duplicate, floorPlane, rough);
    EXPECT_THROW({ [[maybe_unused]] auto result = coincident.step(earth); }, std::domain_error);
}
} // namespace
