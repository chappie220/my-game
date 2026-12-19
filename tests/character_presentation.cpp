#include "engine/core/frame_clock.hpp"
#include "game/character/animation.hpp"
#include "game/character/camera.hpp"
#include "game/xiangzhou/presentation.hpp"

#include <atomic>
#include <gtest/gtest.h>
#include <latch>
#include <limits>
#include <thread>

namespace {
namespace p = omg::physics;
namespace r = p::rigid;
namespace c = omg::character;
using D = glm::dvec3;
using V = glm::vec3;
using Lease = p::CharacterExchange::Lease;
using Publish = r::SnapshotPublish;
constexpr D base(1.e7, -1.e7, 1.e7);

TEST(CharacterPresentation, BusyAndRetiredDeckPagesPreserveTheirOwnGeometry) {
    p::CharacterExchange pages;
    ASSERT_EQ(std::get<r::SnapshotUnavailable>(pages.acquire()), r::SnapshotUnavailable::unpublished);
    r::World world(1, {4, 4, 12, 1}, {base});
    const auto deck = world.create({1, {{r::Box{{1, 1, .25f}}}}, {base}});
    p::CharacterSnapshot s;
    s.deck.emplace(world, deck, p::CharacterStepStatus::advanced);
    ASSERT_EQ(pages.publish(s), Publish::published);
    auto old = std::get<Lease>(pages.acquire());
    world.replaceShape(deck, {{r::Ball{.5f}}});
    s.deck.emplace(world, deck, p::CharacterStepStatus::advanced);
    ASSERT_EQ(pages.publish(s), Publish::published);
    auto second = std::get<Lease>(pages.acquire());
    world.destroy(deck);
    s.deck.reset();
    ASSERT_EQ(pages.publish(s), Publish::published);
    ASSERT_EQ(pages.publish(s), Publish::busy);
    const r::WorldRay ray{base + D(0, 0, 1), D(0, 0, -1), 2};
    const auto firstHit = old.snapshot().deck->probe(ray, .5);
    ASSERT_TRUE(firstHit);
    EXPECT_DOUBLE_EQ(firstHit->distance, .75);
    old = std::move(second);
    const auto nextHit = old.snapshot().deck->probe(ray, .5);
    ASSERT_TRUE(nextHit);
    EXPECT_DOUBLE_EQ(nextHit->distance, .5);
    EXPECT_EQ(pages.publish(s), Publish::published);
    s.current.up = {};
    EXPECT_THROW(EXPECT_EQ(pages.publish(s), Publish::published), std::invalid_argument);
    s.current = {};
    s.consumed.radians = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(EXPECT_EQ(pages.publish(s), Publish::published), std::invalid_argument);
}

TEST(CharacterPresentation, TenThousandPublicationsAndConcurrentShutdown) {
    p::CharacterExchange pages;
    std::latch started(2), last(2), closing(1);
    std::atomic<unsigned> torn{}, finished{};
    auto reader = [&] {
        started.count_down();
        for (;;) {
            auto page = pages.acquire();
            if (auto *lease = std::get_if<Lease>(&page)) {
                const auto &s = lease->snapshot();
                const auto tick = s.tick;
                std::this_thread::yield();
                if (s.tick != tick || s.previous.foot.x != tick - 1 || s.current.foot.x != tick ||
                    s.consumed.sequence != tick || s.velocity.y != -float(tick) ||
                    s.grid->current.origin.z != double(tick) || s.sample(.5).foot.x != tick - .5)
                    ++torn;
                if (tick == 10000) {
                    last.count_down();
                    closing.wait();
                    if (std::get<r::SnapshotUnavailable>(pages.acquire()) != r::SnapshotUnavailable::stopped ||
                        s.current.foot.x != 10000.)
                        ++torn;
                    ++finished;
                    return;
                }
            }
        }
    };
    std::jthread a(reader), b(reader);
    started.wait();
    p::CharacterSnapshot sample;
    sample.grid.emplace();
    for (unsigned tick = 1; tick <= 10000; ++tick) {
        sample.tick = sample.consumed.sequence = tick;
        sample.previous.foot.x = tick - 1;
        sample.current.foot.x = sample.grid->current.origin.z = tick;
        sample.velocity.y = -float(tick);
        auto result = pages.publish(sample);
        while (result == Publish::busy) {
            std::this_thread::yield();
            result = pages.publish(sample);
        }
        EXPECT_EQ(result, Publish::published);
    }
    last.wait();
    pages.stop();
    EXPECT_EQ(pages.publish(sample), Publish::stopped);
    closing.count_down();
    pages.drain();
    EXPECT_EQ(finished.load(), 2u);
    EXPECT_EQ(torn.load(), 0u);
}

struct Session {
    omg::FrameClock clock;
    r::World world{1, {4, 16, 48, 4}, {base}};
    r::Gravity gravity{V(0, 0, -9.81f)};
    p::CharacterCoupling actor{7, {base + D(0, 0, .001)}};
    p::CharacterExchange pages;
    p::YawSample consumed;
    c::CharacterCamera camera;
    c::CharacterAnimationDriver animation;
    explicit Session(c::BindLegs legs) : animation(legs) {
        world.create({2, {{r::Box{V(.25f)}}}, {base + D(3, 1, 1)}, {.2f, 0, 0}, {}, r::Motion::kinematic});
        p::CharacterSnapshot initial;
        initial.current = initial.previous = actor.controller().current();
        EXPECT_EQ(pages.publish(initial), Publish::published);
    }

    struct Frame {
        c::CameraView view;
        c::AnimationFrame animation;
        p::CharacterPose pose;
        D body;
        std::uint64_t tick;
    };
    Frame render(const r::StaticView &scene, double dt, c::CameraInput input, p::LocomotionInput move) {
        const auto timing = clock.advance(dt);
        for (unsigned step = 0; step < timing.fixedSteps; ++step) {
            EXPECT_EQ(world.step(gravity, scene).status, r::Status::advanced);
            move.yaw = float(input.latest.radians - consumed.radians);
            const auto motion = actor.step(scene, world, gravity, {}, move);
            EXPECT_EQ(motion.movement.status, p::CharacterStepStatus::advanced);
            if (motion.movement.status == p::CharacterStepStatus::advanced)
                consumed = input.latest;
            EXPECT_EQ(pages.publish(p::capture(actor, motion, world, consumed)), Publish::published);
        }
        auto lease = std::get<Lease>(pages.acquire());
        const auto &snapshot = lease.snapshot();
        const auto before = actor.controller().current();
        auto view = camera.update(snapshot, scene, timing.alpha, dt, input);
        auto frame = animation.update(snapshot, scene, timing.alpha, dt);
        EXPECT_EQ(before.foot, actor.controller().current().foot);
        EXPECT_EQ(before.forward, actor.controller().current().forward);
        return {view, frame, snapshot.sample(timing.alpha), world.snapshot().bodies.front().current.center,
                snapshot.tick};
    }
};

TEST(CharacterPresentation, ReplayThroughClockWorldControllerAndSkinnedAvatar) {
    r::StaticTable table(r::Grid{base - D(8), 16, {1, 1, 1}}, 1);
    const D a = base + D(-6, -6, 0), b = base + D(6, -6, 0), h(0, 12, 0);
    const r::WorldTriangle floor[]{{a, b, b + h, 1}, {a, b + h, a + h, 2}};
    const r::Command mount = r::Mount{{0, 1}, r::cook({1, 1}, 1, {base}, floor)};
    r::PagePair commands(1);
    ASSERT_EQ(r::seal(commands, {1, 1, {&mount, 1}}), r::Publish::accepted);
    ASSERT_EQ(r::commit(table, commands, 1), r::Commit::applied);
    const auto scene = table.view();
    const c::Model model(OMG_TEST_CHARACTER_GLB);
    const auto profile = c::randomize(83);
    const auto bind = model.legs(profile);
    for (unsigned hz : {120u, 240u}) {
        Session first(bind), replay(bind);
        unsigned jumps = 0;
        const unsigned count = hz / 6;
        for (unsigned i = 1; i <= count; ++i) {
            SCOPED_TRACE(testing::Message() << hz << " Hz frame " << i);
            const c::CameraInput view{{i, .01 * i}, .25 * std::sin(.1 * i),
                i < count / 2 ? c::Perspective::first : c::Perspective::third};
            const p::LocomotionInput move{{1, 0, 0}, p::Gait::Jog, i == hz / 10};
            const auto l = first.render(scene, 1. / hz, view, move);
            const auto r = replay.render(scene, 1. / hz, view, move);
            ASSERT_EQ(l.tick, r.tick);
            ASSERT_EQ(l.body, r.body);
            ASSERT_EQ(l.pose.foot, r.pose.foot);
            ASSERT_EQ(l.pose.forward, r.pose.forward);
            ASSERT_EQ(l.pose.up, r.pose.up);
            ASSERT_EQ(l.pose.stance, r.pose.stance);
            ASSERT_EQ(l.view.eye, r.view.eye);
            ASSERT_EQ(l.view.forward, r.view.forward);
            ASSERT_EQ(l.view.up, r.view.up);
            ASSERT_EQ(l.view.arm, r.view.arm);
            ASSERT_EQ(l.view.visibility, r.view.visibility);
            ASSERT_EQ(l.animation, r.animation);
            jumps += l.animation.jumped;
            // Include the existing Xiangzhou presentation consumer. Compare
            // actual skinned vertices and indices rather than a pose hash.
            const auto left = omg::xiangzhou::avatar(model, profile, l.animation.pose);
            const auto right = omg::xiangzhou::avatar(model, profile, r.animation.pose);
            ASSERT_EQ(left.crown, right.crown);
            ASSERT_EQ(left.eyeZ, right.eyeZ);
            ASSERT_FALSE(left.parts.empty());
            ASSERT_EQ(left.parts.size(), right.parts.size());
            for (std::size_t k = 0; k < left.parts.size(); ++k) {
                const auto &x = *left.parts[k].mesh, &y = *right.parts[k].mesh;
                ASSERT_EQ(x.indices, y.indices);
                ASSERT_TRUE(std::ranges::equal(x.vertices, y.vertices, [](const auto &u, const auto &v) {
                    return u.position == v.position && u.normal == v.normal && u.tangent == v.tangent &&
                           u.uv == v.uv && u.albedo == v.albedo && u.metalRough == v.metalRough;
                }));
            }
        }
        EXPECT_EQ(jumps, 1u);
        EXPECT_EQ(first.actor.locomotion().tick(), 10u);
        EXPECT_GT(first.actor.controller().current().foot.x, base.x);
    }
}
} // namespace
