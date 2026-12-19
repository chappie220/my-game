#include "engine/physics/physics_space.hpp"
#include <algorithm>
#include <array>
#include <gtest/gtest.h>
#include <limits>

namespace {
using namespace omg::physics;
using namespace omg::physics::rigid;
using Level = omg::world::Fidelity;
using D = glm::dvec3;
using V = glm::vec3;
constexpr D anchor{-1.e7, 1.e7, 1.e7};
constexpr Budget budget{16, 64, 192, 16};
const CoverageQuery covered = [](const Sweep &) { return Coverage::ready; };
const CoverageQuery pending = [](const Sweep &) { return Coverage::pending; };

Body member(BodyId id, double x = 0) {
    return {id, {{Ball{.5f}}}, {anchor + D(x, 0, 0)}};
}

TEST(PhysicsIslands, LargeWorldBubbleAndRotatingGridRoundTrips) {
    World w(1, budget);
    PhysicsBubble bubble(w);
    auto body = member(11);
    body.pose.center += D(3.125, -1.125, 2.25);
    body.velocity = {290, -85.5f, 32};
    body.spin = {0, .25f, .5f};
    bubble.add(body, 23);
    const auto initial = body.pose.center;
    const D velocity{287.75, -86.25, 32};
    const D omega{0, .25, .5};
    double displacement = 0, jump = 0;
    for (unsigned i = 0; i < 1000; ++i) {
        const auto tick = i * 1000ull;
        ASSERT_EQ(bubble.update(tick, anchor, covered), BubbleStatus::ready);
        ASSERT_TRUE(bubble.handle(11));
        ASSERT_FALSE(bubble.record(11));
        const auto h = *bubble.handle(11);
        ASSERT_TRUE(w.alive(h));
        const auto &s = w.snapshot().bodies.front();
        displacement = std::max(displacement, glm::length(s.current.center - initial));
        ASSERT_EQ(bubble.update(tick + 1, anchor + D(700, 0, 0), covered), BubbleStatus::ready);
        ASSERT_FALSE(w.alive(h));
        ASSERT_TRUE(w.snapshot().bodies.empty());
        ASSERT_EQ(bubble.update(tick + 997, anchor, pending), BubbleStatus::waitingForCoverage);
        ASSERT_FALSE(bubble.handle(11));
        auto record = bubble.record(11).value();
        ASSERT_EQ(record.tick, tick + 997);
        ASSERT_EQ(record.id, 11u);
        ASSERT_EQ(record.shapeRevision, 23u);
        const auto axes = glm::mat3_cast(glm::angleAxis(.013 * i, glm::normalize(D(1, 2, -3))));
        LocalGrid grid({anchor, axes}, velocity, omega, D(0), D(0));
        const auto cabin = grid.enter(record.state);
        const auto outside = grid.leave(cabin);
        displacement = std::max(displacement, glm::length(outside.pose.center - initial));
        jump = std::max(jump, glm::length(D(outside.velocity - body.velocity)));
        ASSERT_LT(glm::length(outside.spin - body.spin), 1.e-5f);
        ASSERT_GT(std::abs(glm::dot(outside.pose.rotation, body.pose.rotation)), .99999f);
        record.state = outside;
        bubble.write(record);
    }
    RecordProperty("peak_position_mm", std::to_string(displacement * 1.e3));
    RecordProperty("peak_velocity_mm_s", std::to_string(jump * 1.e3));
    EXPECT_LT(displacement, .001);
    EXPECT_LT(jump, .001);
}

TEST(PhysicsIslands, CoMovingPassengerCrossesMovingDoorstep) {
    const D velocity{300, 180, -60};
    const D seat{2.123, -3.75, .125};
    MotionState passenger{{anchor + seat}, V(velocity), V(0)};
    double peak = 0, jump = 0;
    for (unsigned i = 0; i < 1000; ++i) {
        const auto sample = [&](unsigned tick) {
            return LocalGrid({anchor + velocity * (tick / 60.), glm::dmat3(1)}, velocity, {}, {}, {});
        };
        const auto local = sample(i).enter(passenger);
        peak = std::max(peak, glm::length(local.pose.center - seat));
        EXPECT_EQ(local.velocity, V(0));
        const auto next = sample(i + 1).leave(local);
        jump = std::max(jump, glm::length(D(next.velocity - passenger.velocity)));
        passenger = next;
    }
    RecordProperty("moving_position_mm", std::to_string(peak * 1.e3));
    RecordProperty("moving_velocity_mm_s", std::to_string(jump * 1.e3));
    EXPECT_LT(peak, .001);
    EXPECT_LT(jump, .001);
}

TEST(PhysicsIslands, VehicleAccelerationEntersLocalWorldSubsteps) {
    // Local x points along world y, local y along negative world x.
    const glm::dmat3 axes{D(0, 1, 0), D(-1, 0, 0), D(0, 0, 1)};
    LocalGrid grid({anchor, axes}, D(300, 20, 0), D(0, 0, 2), D(0, 3, 0), D(0, 0, 4));
    MotionState passenger{{anchor + D(0, 2, 0)}, V(296, 20, 0), V(0, 0, 2)};
    const auto stationary = grid.enter(passenger);
    EXPECT_EQ(stationary.pose.center, D(2, 0, 0));
    EXPECT_EQ(stationary.velocity, V(0));
    EXPECT_EQ(stationary.spin, V(0));
    const D gravity{0, 0, -10};
    // Origin -3x, Coriolis +4x, centrifugal +8x and Euler -8y.
    EXPECT_EQ(grid.acceleration(D(2, 0, 0), D(0, 1, 0), gravity), D(9, -8, -10));
    World cabin(1, budget);
    cabin.create({1, {{Ball{.5f}}}, stationary.pose, V(0, 1, 0)});
    cabin.configure({1. / 60, 4, 2});
    const auto result = cabin.step(Gravity(grid, gravity), covered);
    ASSERT_EQ(result.status, Status::advanced);
    D r(2, 0, 0), v(0, 1, 0);
    for (unsigned i = 0; i < 4; ++i) {
        const auto a = D(-3 + 4 * v.y + 4 * r.x + 4 * r.y, -4 * v.x + 4 * r.y - 4 * r.x, -10);
        v += a / 240.;
        r += v / 240.;
    }
    const auto &s = cabin.snapshot().bodies.front();
    EXPECT_LT(glm::length(D(s.velocity) - v), 1.e-6);
    EXPECT_LT(glm::length(s.current.center - r), 1.e-7);
    EXPECT_THROW(LocalGrid({anchor, glm::dmat3(2)}, {}, {}, {}, {}), std::invalid_argument);
    EXPECT_THROW(LocalGrid({}, {}, {}, D(std::numeric_limits<double>::infinity()), {}),
                 std::invalid_argument);
}

TEST(PhysicsIslands, BubbleHysteresisWorldAuthorityAndNoCatchUp) {
    World w(1, budget);
    PhysicsBubble bubble(w);
    bubble.add(member(1), 2);
    auto sample = [&](unsigned tick, double distance, Level expected) {
        ASSERT_EQ(bubble.update(tick, anchor + D(distance, 0, 0), covered), BubbleStatus::ready);
        ASSERT_EQ(bubble.tier(1), expected);
        EXPECT_EQ(w.snapshot().bodies.size(), expected == Level::Local ? 1u : 0u);
        EXPECT_NE(bubble.handle(1).has_value(), bubble.record(1).has_value());
    };
    sample(0, 128, Level::Local);
    sample(1, 148, Level::Local);
    sample(2, 149, Level::Street);
    sample(3, 129, Level::Street);
    sample(4, 532, Level::Street);
    sample(5, 533, Level::Distant);
    sample(6, 513, Level::Distant);
    sample(7, 512, Level::Street);
    auto record = bubble.record(1).value();
    record.state.velocity = V(60, 0, 0);
    bubble.write(record);
    const auto sweep = bubble.prefetch(1);
    EXPECT_NEAR(glm::length(sweep.end - sweep.start), 31., 1.e-7);
    sample(8, 200, Level::Street);
    EXPECT_EQ(bubble.record(1)->state.pose.center, anchor + D(1, 0, 0));
    sample(9, 800, Level::Distant);
    EXPECT_EQ(bubble.update(15000, anchor, pending), BubbleStatus::waitingForCoverage);
    sample(16000, 0, Level::Local);
    const auto &s = w.snapshot().bodies.front();
    EXPECT_EQ(s.current.center, anchor + D(2, 0, 0));
    EXPECT_EQ(s.velocity, record.state.velocity);
    EXPECT_THROW(bubble.write(record), std::invalid_argument);
    EXPECT_THROW(
        {
            auto result = bubble.update(42, anchor, covered);
            EXPECT_EQ(result, BubbleStatus::ready);
        },
        std::invalid_argument);
}

TEST(PhysicsIslands, FullBubbleRetiresBeforeLowerIdArrives) {
    World w(1, budget);
    PhysicsBubble bubble(w);
    bubble.add(member(1, 700), 1);
    bubble.add(member(2), 1);
    ASSERT_EQ(bubble.update(0, anchor, covered), BubbleStatus::ready);
    ASSERT_EQ(w.snapshot().bodies.front().id, 2u);
    const auto previous = bubble.handle(2).value();
    ASSERT_EQ(bubble.update(1, anchor + D(700, 0, 0), pending), BubbleStatus::waitingForCoverage);
    EXPECT_TRUE(w.alive(previous));
    ASSERT_EQ(bubble.update(2, anchor + D(700, 0, 0), covered), BubbleStatus::ready);
    EXPECT_FALSE(w.alive(previous));
    ASSERT_EQ(w.snapshot().bodies.size(), 1u);
    EXPECT_EQ(w.snapshot().bodies.front().id, 1u);
    EXPECT_EQ(bubble.tier(2), Level::Distant);
}

TEST(PhysicsIslands, WaitingMiddleTierNeverReplaysFrozenMotion) {
    World w(1, budget);
    PhysicsBubble bubble(w);
    auto body = member(17, 200);
    body.velocity = {2, 0, -4};
    bubble.add(body, 1);
    ASSERT_EQ(bubble.update(0, anchor, covered), BubbleStatus::ready);
    EXPECT_EQ(bubble.tier(17), Level::Street);
    for (unsigned i = 1; i <= 600; ++i)
        ASSERT_EQ(bubble.update(i, body.pose.center, pending), BubbleStatus::waitingForCoverage);
    ASSERT_EQ(bubble.update(1500, body.pose.center, covered), BubbleStatus::ready);
    EXPECT_EQ(w.snapshot().bodies.front().current.center, body.pose.center);
    EXPECT_EQ(w.snapshot().bodies.front().velocity, body.velocity);
}

TEST(PhysicsIslands, BubblePromotesConnectedBodiesAndIncomingCollision) {
    World w(5, budget);
    PhysicsBubble bubble(w);
    bubble.add(member(3, 204), 1);
    bubble.add(member(1, 200), 1, true);
    bubble.add(member(2, 202), 1);
    auto moving = member(4, 210);
    moving.velocity = {120, 0, 0};
    bubble.add(moving, 1);
    bubble.add(member(5, 212.9), 1);
    const std::array<ConstraintLink, 2> chain{{{2, 3}, {1, 2}}};
    ASSERT_EQ(bubble.update(0, anchor, covered, chain), BubbleStatus::ready);
    ASSERT_EQ(w.snapshot().bodies.size(), 5u);
    for (unsigned id = 1; id <= 5; ++id)
        EXPECT_EQ(bubble.tier(id), Level::Local);
    ASSERT_EQ(bubble.update(1, anchor, covered), BubbleStatus::ready);
    EXPECT_EQ(bubble.tier(2), Level::Street);
    EXPECT_EQ(bubble.tier(3), Level::Street);
}

TEST(PhysicsIslands, BubbleReadsActualIslandWithoutExplicitLinks) {
    World w(3, budget);
    PhysicsBubble bubble(w);
    bubble.add(member(2, 2), 1);
    bubble.add(member(3, 1), 1);
    bubble.add(member(4, 0), 1, true);
    ASSERT_EQ(bubble.update(0, anchor, covered), BubbleStatus::ready);
    ASSERT_EQ(w.step(Gravity(V(0)), covered).status, Status::advanced);
    ASSERT_EQ(bubble.update(1, anchor + D(300, 0, 0), covered), BubbleStatus::ready);
    EXPECT_EQ(w.snapshot().bodies.size(), 3u);
    EXPECT_EQ(bubble.tier(2), Level::Local);
}
TEST(PhysicsIslands, CapacityAndGeometryAreOwnedAtBubbleBarrier) {
    World w(1, budget);
    PhysicsBubble bubble(w);
    bubble.add(member(1, 0), 1);
    bubble.add(member(2, 150), 1);
    ASSERT_EQ(bubble.update(0, anchor, covered), BubbleStatus::ready);
    const auto resident = *bubble.handle(1);
    EXPECT_EQ(bubble.update(1, anchor + D(75, 0, 0), covered), BubbleStatus::insufficientCapacity);
    EXPECT_EQ(bubble.handle(1), resident);
    EXPECT_FALSE(bubble.handle(2));
    bubble.replaceShape(1, {{Ball{1.f}}}, 2);
    const auto radius = bubble.prefetch(1).radius;
    ASSERT_EQ(bubble.update(2, anchor + D(900, 0, 0), covered), BubbleStatus::ready);
    EXPECT_EQ(bubble.record(1)->shapeRevision, 2u);
    ASSERT_EQ(bubble.update(3, anchor, covered), BubbleStatus::ready);
    EXPECT_EQ(bubble.prefetch(1).radius, radius);
    EXPECT_THROW(bubble.replaceShape(1, {{Ball{1.f}}}, 2), std::invalid_argument);
}

TEST(PhysicsIslands, MiddleTierReportsPendingMovement) {
    World w(1, budget);
    PhysicsBubble bubble(w);
    auto body = member(17, 200);
    body.velocity = {3, 0, 0};
    bubble.add(body, 1);
    ASSERT_EQ(bubble.update(0, anchor, covered), BubbleStatus::ready);
    EXPECT_EQ(bubble.update(1, anchor, pending), BubbleStatus::waitingForCoverage);
    EXPECT_EQ(bubble.update(2, anchor, pending), BubbleStatus::waitingForCoverage);
    EXPECT_EQ(bubble.update(300, anchor, covered), BubbleStatus::ready);
    EXPECT_EQ(bubble.record(17)->state.pose.center, body.pose.center);
}
} // namespace
