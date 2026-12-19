#include "engine/physics/character_coupling.hpp"

#include <gtest/gtest.h>

namespace {
using namespace omg::physics;
namespace r = omg::physics::rigid;
using D = glm::dvec3;
using V = glm::vec3;

// Equatorial tangent frame: +X up, -Z forward.
constexpr D origin{1.e7, 0, 0};
constexpr V up{1, 0, 0}, forward{0, 0, -1};
const r::Gravity radial(D(0), 9.81f);
constexpr r::Budget budget{16, 64, 192, 8};

void mount(r::StaticTable &table) {
    const D a = origin + D(0, -6, -6), b = origin + D(0, 6, -6), delta(0, 0, 12);
    const r::WorldTriangle floor[]{{a, b, b + delta, 1}, {a, b + delta, a + delta, 2}};
    r::PagePair pages(1);
    const r::Command command = r::Mount{{0, 1}, r::cook({1, 1}, 1, {origin}, floor)};
    ASSERT_EQ(r::seal(pages, {1, 1, {&command, 1}}), r::Publish::accepted);
    ASSERT_EQ(r::commit(table, pages, 1), r::Commit::applied);
}

r::Body crate(float width, float height) {
    return {11, {{r::Box{{height * .5f, .6f, width * .5f}}}},
            {origin + D(height * .5, 0, -width * .5)}};
}

TEST(PlanetCharacter, RadialMantleVaultAndSwimOntoSleepingCargo) {
    r::StaticTable table(r::Grid{origin - D(8), 16, {1, 1, 1}}, 1);
    mount(table);
    const auto view = table.view();
    enum class Route { climb, vault, swim };
    for (auto route : {Route::climb, Route::vault, Route::swim}) {
        SCOPED_TRACE(int(route));
        r::World world(1, budget, {origin});
        world.execution({1, true});
        const bool vault = route == Route::vault, swim = route == Route::swim;
        const float width = vault ? .5f : 1.f, height = swim ? 2.6f : 1.f;
        const auto box = world.create(crate(width, height));
        for (unsigned i = 0; i < 120; ++i)
            ASSERT_EQ(world.step(radial, view).status, r::Status::advanced);
        ASSERT_TRUE(world.sleeping(box));

        LocomotionEnvironment env;
        if (swim) {
            env.water = [](D p, V axis, std::uint64_t) -> WaterResult {
                const double sea = origin.x + 2.3;
                const float depth = float(sea - glm::length(p));
                if (depth <= 0)
                    return Dry{};
                return Submerged{1, glm::normalize(p) * sea, axis, depth, std::min(1.f, depth / 1.8f), {}, 1000};
            };
        }
        CharacterCoupling player(42, {origin + D(swim ? .95 : .001, 0, .6), up, forward});
        const auto before = player.step(view, world, radial, env, {});
        ASSERT_EQ(before.movement.to, swim ? LocomotionState::Swimming : LocomotionState::Grounded);
        const auto start = player.step(view, world, radial, env, {.climb = true});
        ASSERT_EQ(start.movement.action, Action::started);
        ASSERT_EQ(start.movement.to, vault ? LocomotionState::Vault : LocomotionState::Mantle);
        unsigned frames = 0;
        for (; frames < 100; ++frames) {
            ASSERT_EQ(world.step(radial, view).status, r::Status::advanced);
            const auto previous = player.controller().current().foot;
            const auto move = player.step(view, world, radial, env, {});
            ASSERT_EQ(move.movement.status, CharacterStepStatus::advanced);
            const auto foot = player.controller().current().foot;
            ASSERT_LT(glm::length(foot - previous), .068);
            ASSERT_LT(glm::length(V(glm::normalize(foot)) - player.controller().current().up), 1.e-6f);
            const auto center = world.state(box)->current.center;
            const double top = center.x + .5 * height;
            if (foot.z < 0 && foot.z > -width)
                ASSERT_GE(foot.x, top - .0001);
            if (move.movement.action == Action::completed) {
                EXPECT_EQ(move.movement.to, LocomotionState::Grounded);
                if (vault) {
                    EXPECT_LT(foot.z, -width - .26);
                    EXPECT_NEAR(foot.x, origin.x + .001, .0001);
                } else {
                    EXPECT_EQ(move.support, box);
                    EXPECT_NEAR(foot.x, top + .001, .0001);
                }
                break;
            }
            ASSERT_EQ(move.movement.action, Action::progressing);
        }
        ASSERT_LT(frames, 100u);
    }
}

TEST(PlanetCharacter, MovingReplacedOrRecycledClimbTargetAbortsAtLastPose) {
    r::StaticTable table(r::Grid{origin - D(8), 16, {1, 1, 1}}, 1);
    mount(table);
    const auto view = table.view();
    enum class Change { slide, replace, recycle };
    for (auto change : {Change::slide, Change::replace, Change::recycle}) {
        r::World world(1, budget, {origin});
        const auto box = world.create(crate(1, 1));
        CharacterCoupling player(42, {origin + D(.001, 0, .6), up, forward});
        const auto start = player.step(view, world, radial, {}, {.climb = true});
        ASSERT_EQ(start.movement.action, Action::started);
        for (unsigned n = 0; n < 6; ++n)
            ASSERT_EQ(player.step(view, world, radial, {}, {}).movement.action, Action::progressing);
        const auto foot = player.controller().current().foot;
        switch (change) {
        case Change::slide:
            world.setVelocity(box, {0, 1, 0}, {});
            ASSERT_EQ(world.step(radial, view).status, r::Status::advanced);
            break;
        case Change::replace:
            world.replaceShape(box, crate(1, 1).parts);
            break;
        case Change::recycle:
            world.destroy(box);
            ASSERT_EQ(world.create(crate(1, 1)).slot, box.slot);
            break;
        }
        const auto after = player.step(view, world, radial, {}, {});
        ASSERT_EQ(after.movement.action, Action::aborted);
        EXPECT_EQ(after.movement.rejection, ClimbRejection::targetChanged);
        EXPECT_EQ(player.controller().current().foot, foot);
    }
}
} // namespace
