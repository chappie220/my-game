#include "game/runtime/planet_water.hpp"

#include "engine/planet/coordinates.hpp"
#include "engine/physics/character_coupling.hpp"
#include "game/runtime/planet_collision.hpp"
#include "engine/terrain/hydrograph.hpp"
#include <gtest/gtest.h>
#include <thread>

namespace {
using namespace omg::planet;
namespace p = omg::physics;
namespace r = p::rigid;
using D = glm::dvec3;
using V = glm::vec3;
using Mode = p::LocomotionState;

// A real, one-ring, level-19 cover around each surveyed point. Commit
// only after the stream has retired all of the upload candidates.
struct Survey {
    Definition world;
    omg::TaskSystem workers{2};
    omg::ResourceManager catalog{workers};
    TileStream stream{catalog, world, 9, 9, 18, playableTerrain};
    PlanetCollision table{world};

    void mount(D up) {
        auto t = locate(up, 19);
        std::vector<Request> requests;
        for (unsigned i = 0; i < 9; ++i) {
            const Tile tile{t.face, 19, t.x + i % 3 - 1, t.y + i / 3 - 1};
            requests.push_back({{tile, 0}, 1., 0.});
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        do {
            stream.update(requests);
            stream.submitted();
            std::this_thread::yield();
        } while (!stream.settled() && std::chrono::steady_clock::now() < deadline);
        ASSERT_TRUE(stream.settled());
        table.sync(stream);
    }
};

TEST(PlanetCharacter, OceanBedSupportsWadingDivingAndWalkingAshore) {
    Survey bath;
    const D radial = glm::normalize(D(.781598263005491, -.083908587027065, -.618112857243660));
    const auto axes = Tangent::at(radial).axes;
    const D seaward = axes[0] * std::sin(.9) + axes[1] * std::cos(.9);
    ASSERT_NO_FATAL_FAILURE(bath.mount(radial));
    const auto view = bath.table.view();
    const auto result = r::cast(view, {radial * (bath.world.radius + 3.), -radial, 4});
    ASSERT_TRUE(std::holds_alternative<r::Hit>(result));
    const auto start = std::get<r::Hit>(result).point + radial * .01;
    p::CharacterCoupling c(11, {start, V(radial), V(seaward)});
    r::World bodies(1, {4, 4, 12, 4}, {start});
    const r::Gravity g(D(0), 9.81f);
    p::LocomotionEnvironment env;
    env.water = [&](D foot, V up, std::uint64_t) { return waterAt(bath.world, view, foot, up, 1.8f); };
    const auto position = [&] { return c.controller().current().foot; };
    const auto depth = [&] { return bath.world.radius - glm::length(position()); };
    const auto step = [&](float drive, float dive = 0) {
        const auto motion = c.step(view, bodies, g, env, {V(seaward) * drive, p::Gait::Sprint, false, false, dive});
        EXPECT_EQ(motion.movement.status, p::CharacterStepStatus::advanced);
        EXPECT_GT(glm::dot(c.controller().current().up, V(glm::normalize(position()))), .99999f);
        return motion.movement.to;
    };
    for (int i = 0; i < 10; ++i)
        step(0);
    ASSERT_EQ(c.locomotion().state(), Mode::Grounded);
    bool wet = false;
    for (int i = 0; i < 400 && glm::dot(position() - start, seaward) < 15.; ++i)
        wet |= step(1) == Mode::Wading;
    EXPECT_TRUE(wet);
    ASSERT_EQ(c.locomotion().state(), Mode::Swimming);
    EXPECT_NEAR(depth(), 1.8 * .75 / 1.025, .1);
    for (int i = 0; i < 80; ++i)
        ASSERT_EQ(step(0, -1), Mode::Underwater);
    EXPECT_GT(depth(), 1.8);
    const auto floor = r::cast(view, {position(), -radial, 3.});
    ASSERT_TRUE(std::holds_alternative<r::Hit>(floor));
    EXPECT_GE(std::get<r::Hit>(floor).distance, 0);
    const auto datum = flightDatum(bath.world, std::get<r::Hit>(floor).point);
    EXPECT_NEAR(glm::length(datum) - bath.world.radius, 0., 1.e-6);
    for (int i = 0; i < 120 && c.locomotion().state() == Mode::Underwater; ++i)
        step(0, 1);
    ASSERT_EQ(c.locomotion().state(), Mode::Swimming);
    wet = false;
    for (int i = 0; i < 600 && c.locomotion().state() != Mode::Grounded; ++i)
        wet |= step(-1) == Mode::Wading;
    EXPECT_TRUE(wet);
    EXPECT_EQ(c.locomotion().state(), Mode::Grounded);
    EXPECT_LT(depth(), .05);
}

TEST(PlanetCharacter, HighlandLakeAndIncisedRiverShareTerrainDatum) {
    for (const Tile site : {Tile{4,16,17130,57261}, Tile{3,16,18597,28512}}) {
        Survey bath;
        const auto radial = direction(site);
        ASSERT_NO_FATAL_FAILURE(bath.mount(radial));
        const auto view = bath.table.view();
        const auto column = waterColumn(bath.world, radial);
        ASSERT_TRUE(column);
        const bool lake = site.face == 4;
        ASSERT_EQ(column->kind, lake ? WaterKind::lake : WaterKind::river);
        EXPECT_NEAR(column->elevation, lake ? 3026.302 : 745.383, .005);
        const auto foot = radial * (bath.world.radius + column->elevation - 1.5);
        const auto sample = waterAt(bath.world, view, foot, V(radial), 1.8f);
        ASSERT_TRUE(std::holds_alternative<p::Submerged>(sample));
        const auto &water = std::get<p::Submerged>(sample);
        EXPECT_NEAR(water.depth, 1.5f, 1.e-5f);
        EXPECT_NEAR(water.immersion, 1.5f / 1.8f, 1.e-5f);
        EXPECT_NEAR(glm::length(water.surface) - bath.world.radius, column->elevation, 1.e-5);
        EXPECT_NEAR(glm::dot(water.flow, water.normal), 0.f, 1.e-6f);
        if (lake)
            EXPECT_EQ(water.flow, V(0));
        else {
            EXPECT_GT(glm::length(water.flow), .1f);
            EXPECT_LT(glm::dot(water.flow, V(radial)), 0.f);
        }
        const auto bed = r::cast(view, {water.surface, -radial, 5.});
        ASSERT_TRUE(std::holds_alternative<r::Hit>(bed));
        const auto datum = flightDatum(bath.world, std::get<r::Hit>(bed).point);
        EXPECT_NEAR(glm::distance(datum, water.surface), 0., 1.e-5);
        EXPECT_NEAR(std::get<r::Hit>(bed).distance, lake ? 1.984 : 3.5, .005);
        EXPECT_TRUE(std::holds_alternative<p::Dry>(waterAt(bath.world, view, foot + radial * 2., V(radial), 1.8f)));
        EXPECT_TRUE(std::holds_alternative<p::Pending>(waterAt(bath.world, view, -foot, V(-radial), 1.8f)));
    }
}
} // namespace
