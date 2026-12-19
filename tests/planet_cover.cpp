#include "game/runtime/planet_collision.hpp"
#include "engine/physics/character_coupling.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/terrain/collision.hpp"

#include <chrono>
#include <gtest/gtest.h>
#include <thread>

namespace {
using namespace omg::planet;
namespace p = omg::physics;
namespace r = p::rigid;
using D = glm::dvec3;
using V = glm::vec3;

// Only the stream owner acknowledges submission. A fully generated set
// still must not become physical until the renderer has finished with it.
struct Cover {
    omg::TaskSystem workers{2};
    omg::ResourceManager resources{workers};
    Definition def{};
    TileStream stream{resources, def};
    PlanetCollision collision{def};

    void publish(std::span<const Request> requests) {
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        do {
            stream.update(requests);
            stream.submitted();
            std::this_thread::yield();
        } while (!stream.settled() && std::chrono::steady_clock::now() < limit);
        ASSERT_TRUE(stream.settled());
        collision.sync(stream);
    }
};

TEST(PlanetCharacter, ActiveCoverOnlyAndRadialWalkFreezeResume) {
    Cover t;
    const auto cell = locate({-.2035210376, .3498218489, .9144418305}, 18);
    const std::array requests{Request{{cell, 0}, 1., 0.}};
    const auto up = direction(cell);
    const D approximate = up * t.def.radius;
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    do {
        t.stream.update(requests);
        std::this_thread::yield();
    } while (!t.stream.stats().uploading && std::chrono::steady_clock::now() < limit);
    ASSERT_EQ(t.stream.stats().uploading, 1u);
    t.collision.sync(t.stream);
    EXPECT_EQ(t.collision.cooks(), 0u);
    EXPECT_EQ(t.collision.view().coverage({approximate, approximate, .26f}), p::Coverage::pending);
    ASSERT_TRUE(t.stream.submitted());
    t.collision.sync(t.stream);
    ASSERT_EQ(t.collision.cooks(), 1u);
    const auto floor = ground(t.def, *t.stream.active().front(), up);
    ASSERT_TRUE(floor);
    const D origin = floor->position;
    const V forward = V(Tangent::at(up).axes[0]);
    p::CharacterCoupling actor(1, {origin + .01 * up, V(up), forward});
    const r::Gravity field(D(0), 9.81f);
    r::World world(1, {4, 8, 24, 1}, {origin});
    const p::LocomotionInput walk{forward, p::Gait::Walk};
    for (unsigned i = 0; i < 90; ++i) {
        t.collision.sync(t.stream);
        const auto step = actor.step(t.collision.view(), world, field, {}, walk);
        ASSERT_EQ(step.movement.status, p::CharacterStepStatus::advanced);
        const auto &pose = actor.controller().current();
        EXPECT_LT(glm::length(D(pose.up) - glm::normalize(pose.foot)), 1.e-6);
    }
    ASSERT_EQ(actor.controller().support(), p::Support::grounded);
    const auto foot = actor.controller().current().foot;
    EXPECT_GT(glm::dot(foot - origin, D(forward)), 1.8);
    const auto velocity = actor.controller().velocity();
    ASSERT_NO_FATAL_FAILURE(t.publish({}));
    for (unsigned i = 0; i < 600; ++i) {
        const auto frozen = actor.step(t.collision.view(), world, field, {}, walk);
        ASSERT_EQ(frozen.movement.status, p::CharacterStepStatus::waitingForCoverage);
        ASSERT_EQ(actor.controller().sample(.25).foot, foot);
        ASSERT_EQ(actor.controller().velocity(), velocity);
        ASSERT_EQ(actor.locomotion().tick(), 90u);
    }
    ASSERT_NO_FATAL_FAILURE(t.publish(requests));
    EXPECT_EQ(t.collision.cooks(), 1u);
    auto result = actor.step(t.collision.view(), world, field, {}, walk);
    ASSERT_EQ(result.movement.status, p::CharacterStepStatus::advanced);
    EXPECT_EQ(actor.controller().support(), p::Support::grounded);
    EXPECT_GT(glm::dot(actor.controller().current().foot - foot, D(forward)), .02);
    EXPECT_LT(glm::length(actor.controller().current().foot - foot), .05);
}

TEST(PlanetCharacter, StitchedFaceSeamAndPolarGravity) {
    Cover t;
    const Patch fine{{4, 18, (1u << 18) - 1, 131072}, Right};
    const auto peer = neighbor(fine.tile, Right);
    ASSERT_NE(peer.face, fine.tile.face);
    const Patch coarse{{peer.face, 17, peer.x / 2, peer.y / 2}, 0};
    const std::array requests{Request{fine, 1., 0.}, Request{coarse, 1., 0.},
                              Request{{{2, 18, 131072, 131072}, 0}, 1., 0.},
                              Request{{{0, 18, 131072, 131072}, 0}, 1., 0.}};
    ASSERT_NO_FATAL_FAILURE(t.publish(std::span(requests).first(1)));
    const auto &points = t.stream.active().front()->collision;
    const D point = points[8 * (cells + 1) + cells], axis = glm::normalize(point);
    const r::WorldRay ray{point + 2. * axis, -axis, 4.};
    EXPECT_TRUE(std::holds_alternative<r::Pending>(r::cast(t.collision.view(), ray)));
    ASSERT_NO_FATAL_FAILURE(t.publish(requests));
    const auto scene = t.collision.view();
    ASSERT_EQ(scene.coverage({point, point, .26f}), p::Coverage::ready);
    EXPECT_NEAR(std::get<r::Hit>(r::cast(scene, ray)).distance, 2., .0001);
    const r::Gravity field(D(0), 9.81f);
    for (const auto &lease : t.stream.active()) {
        const auto up = direction(lease->patch.tile);
        const auto floor = ground(t.def, *lease, up);
        ASSERT_TRUE(floor);
        const auto hit = r::cast(scene, {floor->position + up, -up, 2.});
        ASSERT_TRUE(std::holds_alternative<r::Hit>(hit));
        EXPECT_NEAR(std::get<r::Hit>(hit).distance, 1., .0001);
        p::CharacterController actor({floor->position + up, V(up), V(Tangent::at(up).axes[0])});
        ASSERT_EQ(actor.step(scene, field, {}).status, p::CharacterStepStatus::advanced);
        EXPECT_NEAR(glm::length(actor.current().foot - floor->position), 1. - 9.81 / 3600., 1.e-6);
        EXPECT_LT(glm::length(D(actor.current().up) - up), 1.e-6);
    }
}

TEST(PlanetCharacter, AtomicParentReplacementAndStreamIdentity) {
    Cover t;
    const std::array parent{Request{{{4, 17, 60000, 60000}, 0}, 1., 0.}};
    std::array<Request, 4> children;
    for (unsigned i = 0; i < 4; ++i)
        children[i] = {{{4, 18, 120000 + i % 2, 120000 + i / 2}, 0}, 1., 0.};
    ASSERT_NO_FATAL_FAILURE(t.publish(parent));
    const auto scene = t.collision.view().scene();
    ASSERT_NO_FATAL_FAILURE(t.publish(children));
    EXPECT_EQ(t.collision.view().scene(), scene);
    EXPECT_EQ(t.collision.cooks(), 5u);
    for (const auto &source : t.stream.active()) {
        const auto axis = direction(source->patch.tile);
        const auto hit = ground(t.def, *source, axis);
        ASSERT_TRUE(hit);
        EXPECT_NEAR(std::get<r::Hit>(r::cast(t.collision.view(), {hit->position + axis, -axis, 2.})).distance,
                    1., .0001);
    }
    ASSERT_NO_FATAL_FAILURE(t.publish(parent));
    EXPECT_EQ(t.collision.cooks(), 5u);
    auto other = t.def;
    ++other.seed;
    PlanetCollision foreign(other);
    EXPECT_THROW(foreign.sync(t.stream), std::invalid_argument);
    TileStream alternate(t.resources, t.def);
    EXPECT_THROW(t.collision.sync(alternate), std::invalid_argument);
}
} // namespace
