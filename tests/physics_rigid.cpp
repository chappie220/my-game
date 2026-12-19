#include "engine/physics/rigid_world.hpp"
#include "engine/memory/counting_resource.hpp"
#include "engine/core/frame_clock.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <numbers>
#include <stdexcept>

namespace {
using namespace omg::physics;
using namespace omg::physics::rigid;
using V = glm::vec3;
using D = glm::dvec3;
using Q = glm::quat;
constexpr Budget budget{64, 128, 384, 64};
const Gravity earth(V{0, 0, -9.81f}), vacuum(V(0));
const CoverageQuery ready = [](const Sweep &) { return Coverage::ready; };
Body ground(D origin = {}) {
    return {1, {{Box{{36, 10, .5f}}}}, {origin + D{0, 0, -.5}}, {}, {}, Motion::fixed};
}
Body cube(BodyId id, D p) {
    return {id, {{Box{{.5f, .5f, .5f}}}}, {p}};
}
Body ball(BodyId id, D p) {
    return {id, {{Ball{.5f}}}, {p}};
}

TEST(PhysicsRigid, StackForSixtySeconds) {
    World w(11, budget);
    w.create(ground());
    for (unsigned i = 0; i < 10; ++i)
        w.create(cube(i + 2, {0, 0, .5 + i}));
    float peak = 0, speed = 0;
    double drift = 0, displacement = 0;
    for (int i = 0; i < 3600; ++i) {
        const auto r = w.step(earth, ready);
        ASSERT_EQ(r.status, Status::advanced);
        if (i < 3000)
            continue;
        ASSERT_EQ(r.contacts, 40u);
        peak = std::max(peak, r.maxDepth);
        for (const auto &s : w.snapshot().bodies.subspan(1)) {
            const auto p = s.current.center;
            drift = std::max(drift, std::hypot(p.x, p.y));
            displacement = std::max(displacement, glm::length(p - D(0, 0, double(s.id) - 1.5)));
            speed = std::max(speed, glm::length(s.velocity));
        }
    }
    RecordProperty("depth_mm", std::to_string(peak * 1000));
    RecordProperty("drift_mm", std::to_string(drift * 1000));
    RecordProperty("displacement_mm", std::to_string(displacement * 1000));
    RecordProperty("speed_mm_s", std::to_string(speed * 1000));
    EXPECT_LT(peak, .001f);
    EXPECT_LT(drift, .002);
    EXPECT_LT(displacement, .002);
}

TEST(PhysicsRigid, FixedClockAndBatchView) {
    World w(2, budget);
    w.create({9, {{Ball{.1f}}}, {{1.e7, 0, 0}}, {1, 0, 0}, {0, 0, 1}});
    w.create(cube(2, {1.e7 + 5, 0, 0}));
    const Schedule high{1. / 120, 2, 2};
    w.configure(high);
    omg::FrameClock clock(high.fixedDelta);
    const auto frame = clock.advance(1.5 * high.fixedDelta);
    ASSERT_EQ(frame.fixedSteps, 1u);
    ASSERT_EQ(w.step(vacuum, ready).status, Status::advanced);
    auto view = w.snapshot();
    std::array<Pose, 2> render;
    view.interpolate(frame.alpha, render);
    EXPECT_EQ(view.bodies[0].id, 2u);
    EXPECT_NEAR(render[1].center.x - 1.e7, 1. / 240, 1.e-8);
    EXPECT_NEAR(render[1].rotation.z, std::sin(1. / 480), 1.e-6);
    EXPECT_THROW(view.interpolate(-.1, render), std::invalid_argument);
    EXPECT_THROW(view.interpolate(.5, std::span(render).first(1)), std::invalid_argument);
    EXPECT_THROW(w.configure({0, 1, 1}), std::invalid_argument);
    EXPECT_THROW(w.configure({1. / 60, 0, 2}), std::invalid_argument);
    EXPECT_THROW(w.configure({}, Spring{-1, 0}), std::invalid_argument);
    EXPECT_THROW(w.create(cube(9, {})), std::invalid_argument);
    EXPECT_THROW(w.reframe({{}, glm::dmat3(2)}), std::invalid_argument);
}

TEST(PhysicsRigid, InclineCriticalAngles) {
    // Place the solver axes along the slope. Resolve gravity into that frame.
    for (bool sliding : {false, true}) {
        double lo = 0, hi = 40;
        for (int probe = 0; probe < 10; ++probe) {
            const double angle = (lo + hi) / 2;
            const double rad = glm::radians(angle);
            World w(2, budget);
            w.create(ground());
            auto b = cube(2, {0, 0, .25});
            b.parts[0].shape = Box{{.5f, .5f, .25f}};
            const float initial = sliding ? 1.f : 0.f;
            b.velocity.x = initial;
            w.create(b);
            const Gravity gravity(V{float(9.81 * std::sin(rad)), 0, float(-9.81 * std::cos(rad))});
            for (int i = 0; i < (sliding ? 15 : 90); ++i)
                ASSERT_EQ(w.step(gravity, ready).status, Status::advanced);
            const auto &s = w.snapshot().bodies[1];
            const bool downhill = sliding ? s.velocity.x > initial : s.current.center.x > .005;
            (downhill ? hi : lo) = angle;
        }
        const auto measured = (hi + lo) / 2;
        const auto expected = glm::degrees(std::atan(sliding ? .4 : .6));
        RecordProperty(sliding ? "dynamic_deg" : "static_deg", std::to_string(measured));
        EXPECT_NEAR(measured, expected, 1.);
    }
}

TEST(PhysicsRigid, FaceTwistSharesTheKineticFrictionLimit) {
    auto after = [](float speed, float dynamic) {
        World w(2, budget);
        auto floor = ground();
        auto body = cube(2, {0, 0, .5});
        floor.material.dynamicFriction = body.material.dynamicFriction = dynamic;
        body.spin.z = speed;
        w.create(floor);
        w.create(body);
        EXPECT_EQ(w.step(earth, ready).status, Status::advanced);
        return w.snapshot().bodies[1].spin.z;
    };
    EXPECT_FLOAT_EQ(after(10, 0), 10);
    EXPECT_NEAR(after(10, .4f), 10 - 6 * .4 * (9.81 / 60) * std::sqrt(.5), 1.e-5);
    EXPECT_NEAR(after(.01f, .4f), 0, 1.e-6);
}

TEST(PhysicsRigid, RadialGravityAndRotatingLocalFrames) {
    const D shift(1.e7, -1.e7, 1.e7);
    World near(2, budget), far(2, budget, {shift, glm::dmat3(1)});
    near.create(ground());
    far.create(ground(shift));
    auto block = cube(2, {0, 0, .5});
    near.create(block);
    block.pose.center += shift;
    far.create(block);
    const Gravity tilted(V{1, 0, -9.81f});
    double worst = 0;
    for (int i = 0; i < 1000; ++i) {
        const glm::dmat3 axes = glm::mat3_cast(glm::angleAxis(i * .017, glm::normalize(D(1, 2, 3))));
        far.reframe({shift + D(i % 9, -i % 11, i % 3), axes});
        ASSERT_EQ(near.step(tilted, ready).status, Status::advanced);
        auto trial = far.step(tilted, ready);
        ASSERT_EQ(trial.status, Status::advanced);
        ASSERT_FALSE(near.contacts().empty());
        ASSERT_EQ(near.contacts().size(), far.contacts().size());
        for (const auto &c : near.contacts()) {
            const auto other = std::ranges::find(far.contacts(), c.feature, &Contact::feature);
            ASSERT_NE(other, far.contacts().end());
            const auto worldPoint = [](const World &w, const Contact &point) {
                const auto &p = w.snapshot().bodies[1].current;
                return p.center + D(p.rotation * point.anchorB);
            };
            worst = std::max(worst, glm::length(worldPoint(far, *other) - shift - worldPoint(near, c)));
        }
    }
    RecordProperty("point_error_mm", std::to_string(worst * 1000));
    EXPECT_LT(worst, .0001);
    World planet(1, budget, {shift, glm::dmat3(1)});
    planet.create(ball(3, shift + D(1, 0, 0)));
    ASSERT_EQ(planet.step(Gravity(shift, 9.81f), ready).status, Status::advanced);
    EXPECT_NEAR(planet.snapshot().bodies[0].velocity.x, -9.81 / 60, 1.e-6);
}

TEST(PhysicsRigid, TipAndRollOnConvexGeometry) {
    std::vector<V> vertices;
    for (int i = 0; i < 8; ++i)
        vertices.push_back(V(i & 1 ? .3f : -.3f, i & 2 ? .35f : -.35f, i & 4 ? .65f : -.65f));
    auto hull = ConvexHull(
        vertices, {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}});
    World w(3, budget);
    w.create(ground());
    const Q q = glm::angleAxis(.85f, V(0, 1, 0));
    w.create({2, {{Capsule{.25f, .5f}}}, {{0, -3, 1.2}, q}, {.2f, 0, 0}, {0, 2, 0}});
    w.create({3, {{hull}}, {{0, 3, 1.2}, q}, {0, 0, 0}, {0, 1, 0}});
    double high = 0;
    for (int i = 0; i < 600; ++i) {
        ASSERT_EQ(w.step(earth, ready).status, Status::advanced);
        for (auto &s : w.snapshot().bodies.subspan(1)) {
            ASSERT_GT(s.current.center.z, .15);
            high = std::max(high, double(glm::length(s.velocity)));
            ASSERT_LT(glm::length(s.spin), 30);
        }
    }
    RecordProperty("peak_m_s", std::to_string(high));
    EXPECT_LT(high, 8.);
    EXPECT_NEAR(w.snapshot().bodies[1].current.center.z, .25, .01);
    EXPECT_NEAR(w.snapshot().bodies[2].current.center.z, .3, .01);
}

TEST(PhysicsRigid, CoverageAndCapacityAreAtomic) {
    omg::CountingResource memory;
    World w(4, budget, {}, memory);
    w.configure({1. / 60, 4, 2});
    w.create(ground());
    w.create(cube(2, {0, 0, .5}));
    auto next = cube(3, {4, 0, .53});
    next.velocity.z = -1;
    w.create(next);
    ASSERT_EQ(w.step(earth, ready).status, Status::advanced);
    ASSERT_EQ(w.contacts().size(), 4u);
    const auto before = w.snapshot().bodies[2];
    const auto cached = w.contacts().front();
    auto unchanged = [&] {
        const auto &s = w.snapshot().bodies[2];
        EXPECT_EQ(s.current.center, before.current.center);
        EXPECT_EQ(s.previous.center, before.current.center);
        EXPECT_EQ(s.velocity, before.velocity);
        EXPECT_EQ(s.spin, before.spin);
        EXPECT_EQ(w.contacts().size(), 4u);
        EXPECT_EQ(w.contacts()[0].support, cached.support);
    };
    const CoverageQuery missing = [](const Sweep &s) {
        return s.start.x > 3 && s.end.z < .505 ? Coverage::pending : Coverage::ready;
    };
    const auto count = memory.allocations();
    for (int i = 0; i < 600; ++i) {
        ASSERT_EQ(w.step(earth, missing).status, Status::waitingForCoverage);
        unchanged();
        for (const double alpha : {0., .25, .5, 1.}) {
            std::array<Pose, 3> poses;
            w.snapshot().interpolate(alpha, poses);
            EXPECT_EQ(poses[2].center, before.current.center);
            EXPECT_EQ(poses[2].rotation, before.current.rotation);
        }
    }
    EXPECT_EQ(memory.allocations(), count);
    for (const Budget small : {Budget{1, 8, 24, 0}, Budget{2, 4, 24, 0}, Budget{2, 8, 12, 0}}) {
        w.reserve(small);
        const auto r = w.step(earth, ready);
        ASSERT_EQ(r.status, Status::insufficientCapacity);
        EXPECT_EQ(r.required.pairs, 2u);
        if (small.pairs == 2) {
            EXPECT_EQ(r.required.points, 8u);
            EXPECT_EQ(r.required.rows, 24u);
        }
        unchanged();
    }
    w.reserve(budget);
    const auto allocations = memory.allocations();
    for (int i = 0; i < 600; ++i)
        ASSERT_EQ(w.step(earth, ready).status, Status::advanced);
    EXPECT_EQ(memory.allocations(), allocations);
    EXPECT_LT(w.snapshot().bodies[2].current.center.z, before.current.center.z);
}

TEST(PhysicsRigid, GenerationReuseDoesNotResurrectContacts) {
    World w(2, budget), foreign(2, budget);
    w.configure({1. / 60, 1, 8});
    w.create(ground());
    auto h = w.create(ball(2, {0, 0, .5}));
    EXPECT_FALSE(foreign.alive(h));
    EXPECT_THROW(foreign.destroy(h), std::invalid_argument);
    for (int i = 0; i < 10000; ++i) {
        auto r = w.step(earth, ready);
        ASSERT_EQ(r.status, Status::advanced);
        ASSERT_EQ(r.warmStarts, 0u);
        ASSERT_GT(w.contacts()[0].support, 0);
        const auto old = h;
        w.destroy(old);
        ASSERT_TRUE(w.contacts().empty());
        h = w.create(ball(2, {0, 0, .5}));
        ASSERT_EQ(old.slot, h.slot);
        ASSERT_NE(old.generation, h.generation);
        ASSERT_FALSE(w.alive(old));
    }
    w.destroy(h);
    EXPECT_THROW(w.destroy(h), std::invalid_argument);
}

TEST(PhysicsRigid, AnchorReuseAndNoGridJumpAt128Metres) {
    World w(3, budget);
    w.configure({1. / 60, 4, 2});
    auto lead = ball(1, {127.999, 0, 0});
    lead.velocity.x = .12f;
    w.create(lead);
    w.create(ball(2, {-2, 0, 0}));
    w.create(ball(3, {-3, 0, 0}));
    for (unsigned i = 0; i < 2; ++i) {
        const auto r = w.step(vacuum, ready);
        EXPECT_EQ(r.status, Status::advanced);
        EXPECT_EQ(r.reinsertions, 0u);
        EXPECT_EQ(r.narrowTests, 1u);
        EXPECT_EQ(r.anchorRefreshes, 3u);
    }
    EXPECT_GT(w.snapshot().bodies.front().current.center.x, 128.);
}

TEST(PhysicsRigid, NearParallelCapsulesAndDistantSubmetreContact) {
    const Capsule rod{.01f, 10};
    const auto tilt = glm::mat3_cast(glm::angleAxis(.0009f, V(0, 1, 0)));
    const glm::mat3 identity(1);
    const V shift(0, .019f, 0);
    ASSERT_TRUE(collide(rod, {}, identity, rod, shift, tilt, .0005f));
    ASSERT_TRUE(collide(rod, shift, tilt, rod, {}, identity, .0005f));
    World w(2, budget);
    w.create({1, {{Ball{.2f}}}, {{1.e7, 0, 0}}});
    w.create({2, {{Ball{.2f}}}, {{1.e7 + .4, 0, 0}}});
    ASSERT_EQ(w.step(vacuum, ready).contacts, 1u);
    EXPECT_NEAR(w.contacts()[0].anchorA.x, .2, 1.e-6);
}

TEST(PhysicsRigid, TriggerKeepsEarlierSubstepsUntilCommit) {
    World w(2, budget);
    w.configure({1. / 60, 4, 2});
    auto sensor = cube(1, {});
    sensor.filter.layer = Layer::trigger;
    sensor.motion = Motion::fixed;
    w.create(sensor);
    auto projectile = ball(2, {.999, 0, 0});
    projectile.velocity.x = 1;
    w.create(projectile);
    ASSERT_EQ(w.step(vacuum, ready).status, Status::advanced);
    ASSERT_EQ(w.triggers().size(), 1u);
    EXPECT_EQ(w.triggers().front().substep, 0u);
    ASSERT_EQ(w.step(vacuum, [](const Sweep &) { return Coverage::pending; }).status,
              Status::waitingForCoverage);
    EXPECT_EQ(w.triggers().size(), 1u);
    ASSERT_EQ(w.step(vacuum, ready).status, Status::advanced);
    EXPECT_TRUE(w.triggers().empty());
}

TEST(PhysicsRigid, FailedReservationPreservesCacheAndRetryBudget) {
    struct FailingResource final : std::pmr::memory_resource {
        int remaining = -1;
        void *do_allocate(std::size_t n, std::size_t align) override {
            if (remaining == 0)
                throw std::bad_alloc();
            if (remaining > 0)
                --remaining;
            return std::pmr::new_delete_resource()->allocate(n, align);
        }
        void do_deallocate(void *p, std::size_t n, std::size_t align) override {
            std::pmr::new_delete_resource()->deallocate(p, n, align);
        }
        bool do_is_equal(const std::pmr::memory_resource &r) const noexcept override { return &r == this; }
    } memory;
    World w(2, budget, {}, memory);
    w.create(ground());
    w.create(cube(2, {0, 0, .5}));
    ASSERT_EQ(w.step(earth, ready).status, Status::advanced);
    const auto *initial = w.contacts().data();
    for (int n = 0; n < 8; ++n) {
        memory.remaining = n;
        EXPECT_THROW(w.reserve({128, 256, 768, 128}), std::bad_alloc);
        EXPECT_EQ(w.contacts().data(), initial);
    }
    memory.remaining = 0;
    for (int i = 0; i < 8; ++i)
        ASSERT_EQ(w.step(earth, ready).status, Status::advanced);
}

TEST(PhysicsRigid, TriggerMaskAndEventCapacity) {
    World w(3, {4, 8, 24, 0});
    auto sensor = cube(1, {});
    sensor.motion = Motion::fixed;
    sensor.filter = {Layer::trigger, 2, 1};
    w.create(sensor);
    auto a = ball(2, {.6, 0, 0}), b = ball(3, {-.6, 0, 0});
    a.filter.mask = 2;
    b.filter.mask = 4;
    w.create(b);
    w.create(a);
    const auto r = w.step(vacuum, ready);
    ASSERT_EQ(r.status, Status::insufficientCapacity);
    EXPECT_EQ(r.required.events, 1u);
    EXPECT_TRUE(w.triggers().empty());
    w.reserve(budget);
    ASSERT_EQ(w.step(vacuum, ready).status, Status::advanced);
    EXPECT_TRUE(w.contacts().empty());
    ASSERT_EQ(w.triggers().size(), 1u);
    EXPECT_EQ(w.triggers()[0].a, 1u);
    EXPECT_EQ(w.triggers()[0].b, 2u);
    EXPECT_EQ(w.snapshot().bodies[1].velocity, V(0));
}

TEST(PhysicsRigid, OneWayDebrisAndSymmetricImpulse) {
    for (bool debris : {false, true}) {
        World w(3, budget);
        w.configure({1. / 60, 1, 8});
        auto a = ball(1, {-1, 0, 0}), b = ball(2, {}), c = ball(3, {1, 0, 0});
        a.velocity.x = 3;
        if (debris)
            b.filter.layer = Layer::debris;
        w.create(c);
        w.create(a);
        w.create(b);
        ASSERT_EQ(w.step(vacuum, ready).status, Status::advanced);
        const auto states = w.snapshot().bodies;
        EXPECT_NEAR(states[0].velocity.x, debris ? 3.f : 1.f, .001);
        EXPECT_NEAR(states[2].velocity.x, debris ? 0.f : 1.f, .001);
    }
}

TEST(PhysicsRigid, KinematicPointVelocityAndImpactCache) {
    World w(2, budget);
    w.configure({1. / 60, 1, 8});
    auto p = ground();
    p.motion = Motion::kinematic;
    p.velocity.z = 1;
    p.spin.y = -1;
    w.create(p);
    auto b = ball(2, {1, 0, .5});
    b.material = {0, 0, .5f};
    w.create(b);
    ASSERT_EQ(w.step(vacuum, ready).status, Status::advanced);
    const auto states = w.snapshot().bodies;
    EXPECT_NEAR(states[1].velocity.z, 3.f, 1.e-5);
    EXPECT_EQ(states[0].velocity, p.velocity);
    EXPECT_EQ(states[0].spin, p.spin);
    ASSERT_EQ(w.contacts().size(), 1u);
    EXPECT_EQ(w.contacts().front().support, 0);
    EXPECT_EQ(w.contacts().front().tangent, glm::vec2(0));
}

TEST(PhysicsRigid, CompoundParallelAxisAndWorldTensor) {
    World w(2, budget);
    w.configure({1. / 60, 1, 8});
    w.create({1, {{Box{{.25f, .25f, .5f}}}}, {{0, .5, -.5}}, {}, {}, Motion::fixed});
    Body compound{2,
                  {{Ball{.25f}, {-.5f, 0, 0}}, {Ball{.25f}, {.5f, 0, 0}}},
                  {{0, 0, .25}, glm::angleAxis(glm::half_pi<float>(), V(0, 0, 1))}};
    compound.velocity.z = -1;
    compound.material = {0, 0, 0};
    w.create(compound);
    ASSERT_EQ(w.step(vacuum, ready).status, Status::advanced);
    const auto &s = w.snapshot().bodies[1];
    constexpr float inertiaPerMass = .4f * .25f * .25f + .5f * .5f;
    const float dv = 1.f / (1 + .25f / inertiaPerMass);
    EXPECT_NEAR(s.velocity.z, -1 + dv, 1.e-5);
    EXPECT_NEAR(s.spin.x, .5f * dv / inertiaPerMass, 1.e-5);
    EXPECT_NEAR(s.spin.y, 0, 1.e-5);
}

TEST(PhysicsRigid, SoftContactAndSupportRescale) {
    World w(2, budget);
    w.create(ground());
    auto b = ball(2, {0, 0, .49});
    w.create(b);
    constexpr float h = 1.f / 60, k = 1000, c = 100;
    const float gamma = 1 / (h * (c + h * k)), beta = h * k / (c + h * k);
    const float invMass = 1 / massProperties(b.parts[0].shape).mass;
    w.configure({1. / 60, 1, 1}, Spring{k, c});
    ASSERT_EQ(w.step(vacuum, ready).status, Status::advanced);
    EXPECT_NEAR(w.contacts()[0].support, beta * .01f / h / (invMass + gamma), 1.e-6);
    for (int i = 0; i < 300; ++i)
        ASSERT_EQ(w.step(earth, ready).status, Status::advanced);
    EXPECT_NEAR(w.snapshot().bodies[1].current.center.z, .5 - 9.81 / (invMass * k), 1.e-5);
    const float previous = w.contacts()[0].support;
    w.configure({1. / 120, 1, 1}, Spring{k, c});
    auto r = w.step(earth, ready);
    ASSERT_EQ(r.status, Status::advanced);
    EXPECT_EQ(r.warmStarts, 1u);
    EXPECT_NEAR(w.contacts()[0].support, previous * .5f, 1.e-5f);
}
} // namespace
