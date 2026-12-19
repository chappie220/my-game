#include "engine/physics/character_coupling.hpp"

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>

namespace {
using namespace omg::physics;
namespace r = omg::physics::rigid;
using D = glm::dvec3;
using V = glm::vec3;
const D base(1.e7, -1.e7, 1.e7), g(0, 0, -9.81);
const r::Gravity gravity{V(g)};
constexpr r::Budget budget{32, 128, 384, 8};
constexpr auto ok = CharacterStepStatus::advanced;
const r::CoverageQuery ready = [](const Sweep &) { return Coverage::ready; };

struct Room {
    r::StaticTable scene;
    explicit Room(D origin, bool ledge = false) : scene(r::Grid{origin - D(32), 64, {1, 1, 1}}, 1) {
        std::vector<r::WorldTriangle> mesh;
        auto strip = [&](double a, double z, double b, double h) {
            const D p = origin + D(a, -8, z), q = origin + D(b, -8, h), y(0, 16, 0);
            mesh.push_back({p, q, q + y, mesh.size() + 1});
            mesh.push_back({p, q + y, p + y, mesh.size() + 1});
        };
        strip(-20, 0, 20, 0);
        if (ledge) {
            strip(0, 0, 0, 1.5);
            strip(0, 1.5, 3, 1.5);
        }
        r::PagePair pages(1);
        r::Command command = r::Mount{{0, 1}, r::cook({1, 1}, 1, {origin}, mesh)};
        EXPECT_EQ(r::seal(pages, {1, 1, {&command, 1}}), r::Publish::accepted);
        EXPECT_EQ(r::commit(scene, pages, 1), r::Commit::applied);
    }
};

glm::dmat3 rotation(double angle) {
    return glm::mat3_cast(glm::angleAxis(angle, D(0, 0, 1)));
}

TEST(CharacterCoupling, ThousandGridCrossingsPreserveBothSamplesAndPointVelocity) {
    Room room(base);
    r::World world(1, budget, {base});
    CharacterCoupling player(7, {base + D(1, 2, .001)});
    ASSERT_EQ(player.step(room.scene.view(), world, gravity, {}, {{1, 0, 0}, Gait::Walk,
                            false, false, .45f}).movement.status, ok);
    const auto &body = player.controller();
    const auto original = body;
    double maxPosition = 0, maxSpeed = 0, maxAngleVector = 0;
    for (int i = 0; i < 1000; ++i) {
        const auto axes = rotation(.031 * i);
        const D origin = base + D(std::cos(.04 * i), std::sin(.04 * i), .3);
        const D linear = axes * D(130, 12, 0), spin(0, 0, .7);
        const r::LocalGrid grid({origin, axes}, linear, spin, {3, 2, .1}, {0, 0, .15});
        const auto prior = body;
        player.enter(grid);
        ASSERT_TRUE(player.inGrid());
        const D p = axes * body.current().foot;
        const D speed = axes * D(body.velocity()) + linear + glm::cross(spin, p);
        maxSpeed = std::max(maxSpeed, glm::length(speed - D(prior.velocity())));
        for (double alpha : {0., .25, .5, 1.}) {
            const auto local = body.sample(alpha), expected = prior.sample(alpha);
            maxPosition = std::max(maxPosition, glm::length(origin + axes * local.foot - expected.foot));
            maxAngleVector = std::max({maxAngleVector, glm::length(axes * D(local.forward) - D(expected.forward)),
                                      glm::length(axes * D(local.up) - D(expected.up))});
        }
        player.leave(grid);
        ASSERT_FALSE(player.inGrid());
        maxSpeed = std::max(maxSpeed, double(glm::length(body.velocity() - original.velocity())));
        maxPosition = std::max(maxPosition, glm::length(body.current().foot - original.current().foot));
        EXPECT_EQ(player.locomotion().tick(), 1u);
    }
    EXPECT_LT(maxPosition, .001);
    EXPECT_LT(maxSpeed, .001);
    EXPECT_LT(maxAngleVector, .0001);
    RecordProperty("max_position_um", std::to_string(maxPosition * 1.e6));
    RecordProperty("max_velocity_um_s", std::to_string(maxSpeed * 1.e6));
    RecordProperty("max_direction_difference", std::to_string(maxAngleVector));
}

TEST(CharacterCoupling, TurningCabinHoldsAnchorAndPermitsJumpCrouchAndPush) {
    Room room({});
    const auto view = room.scene.view();
    r::World world(2, budget);
    auto crate = world.create({1, {{r::Box{{.4f, 1, .6f}}, {}, {1, 0, 0, 0}, 60}},
                              {{3, 0, .601}}});
    world.create({2, {{r::Box{{.08f, 2, 1.5f}}}}, {{4.2, 0, 1.5}}, {}, {}, r::Motion::fixed});
    auto sample = [](double t) {
        const double a = .14 * t + .01 * t * t;
        return r::LocalGrid({base + D(110*t+1.5*t*t, t*t, 0), rotation(a)},
                            {110 + 3*t, 2*t, 0}, {0, 0, .14 + .02*t}, {3, 2, 0}, {0, 0, .02});
    };
    CharacterCoupling player(8, {base + D(0, 0, .001)});
    player.enter(r::LocalGrid({base}, {}, {}, {}, {}));
    const auto &body = player.controller();
    const D anchor = body.current().foot;
    double drift = 0;
    for (int i = 0; i < 600; ++i) {
        const auto grid = sample(i / 60.);
        const auto step = player.step(view, world, r::Gravity(grid, g), {}, {});
        ASSERT_EQ(step.movement.status, ok);
        ASSERT_EQ(body.support(), Support::grounded);
        drift = std::max(drift, glm::length(body.current().foot - anchor));
    }
    EXPECT_LT(drift, .001);
    RecordProperty("cabin_drift_um", std::to_string(drift * 1.e6));
    bool pushed = false, landed = false;
    std::span<const PushRequest> requests;
    for (int i = 0; i < 200; ++i) {
        const auto grid = sample(10. + i / 60.);
        const r::Gravity cabin(grid, g);
        for (const auto &request : requests) {
            ASSERT_EQ(request.target, crate);
            ASSERT_EQ(world.impulseAt(request.target, request.impulse, request.point), r::ImpulseStatus::applied);
            pushed = true;
        }
        ASSERT_EQ(world.step(cabin, view).status, r::Status::advanced);
        LocomotionInput input;
        if (i < 5)
            input.gait = Gait::Crouch;
        if (i == 6)
            input.jump = true;
        if (i >= 80) {
            const D aim = world.state(crate)->current.center - body.current().foot;
            input.move = glm::normalize(V(aim.x, aim.y, 0));
        }
        const auto step = player.step(view, world, cabin, {}, input);
        ASSERT_EQ(step.movement.status, ok) << i;
        requests = step.pushes;
        if (i < 5)
            ASSERT_EQ(body.current().stance, Stance::crouching);
        if (i == 6)
            ASSERT_EQ(step.movement.action, Action::jumped);
        if (i > 10 && body.support() == Support::grounded)
            landed = true;
        ASSERT_LE(body.current().foot.x, 4.12 - .26);
        ASSERT_GE(body.current().foot.z, 0.);
    }
    EXPECT_TRUE(landed);
    EXPECT_TRUE(pushed);
    EXPECT_EQ(player.locomotion().tick(), 800u);
}

TEST(CharacterCoupling, FerryRetainsRotatingFootAnchorAndLaunchMomentum) {
    Room room(base);
    const auto view = room.scene.view();
    r::World world(2, budget, {base});
    const auto ferry = world.create({1, {{r::Box{{3, 3, .2f}}}}, {base + D(0, 0, 1)},
                                     {1, 0, .3f}, {0, 0, .8f}, r::Motion::kinematic});
    CharacterCoupling player(7, {base + D(1, .5, 1.201)});
    ASSERT_EQ(player.step(view, world, gravity, {}, {}).support, ferry);
    const D local(1, .5, .201);
    double worst = 0;
    for (int i = 0; i < 600; ++i) {
        ASSERT_EQ(world.step(gravity, ready).status, r::Status::advanced);
        const auto before = player.controller().current();
        const auto step = player.step(view, world, gravity, {}, {});
        ASSERT_EQ(step.movement.status, ok) << i;
        ASSERT_EQ(step.support, ferry);
        ASSERT_EQ(player.controller().previous().foot, before.foot);
        const auto &p = world.state(ferry)->current;
        const D target = p.center + glm::dquat(p.rotation) * local;
        worst = std::max(worst, glm::length(player.controller().current().foot - target));
    }
    EXPECT_LT(worst, .001);
    RecordProperty("ferry_drift_um", std::to_string(worst * 1.e6));
    const auto speed = player.controller().velocity();
    const auto jump = player.step(view, world, gravity, {}, {.jump = true});
    EXPECT_EQ(jump.movement.action, Action::jumped);
    EXPECT_FALSE(jump.support);
    EXPECT_NEAR(player.controller().velocity().x, speed.x, .001);
    EXPECT_NEAR(player.controller().velocity().y, speed.y, .001);
    EXPECT_GT(player.controller().velocity().z, 5.f);
}

void rideWithRail(float metersPerSecond, int ticks) {
    Room room(base);
    r::World world(2, budget, {base});
    const V speed(metersPerSecond, 0, 0);
    world.create({1, {{r::Box{{2, 2, .2f}}}}, {base + D(0, 0, 1)}, speed, {}, r::Motion::kinematic});
    world.create({2, {{r::Box{{.1f, 1, .5f}}}}, {base + D(-.4, 0, 1.8)}, speed, {}, r::Motion::kinematic});
    CharacterCoupling player(7, {base + D(0, 0, 1.201)});
    const auto view = room.scene.view();
    ASSERT_EQ(player.step(view, world, gravity, {}, {}).movement.status, ok);
    for (int i = 1; i <= ticks; ++i) {
        ASSERT_EQ(world.step(gravity, ready).status, r::Status::advanced);
        ASSERT_EQ(player.step(view, world, gravity, {}, {}).movement.status, ok);
        ASSERT_NEAR(player.controller().current().foot.x - base.x, metersPerSecond * i / 60., .0001);
    }
}

TEST(CharacterCoupling, CoMovingRailCannotCarryPassengerTwice) {
    rideWithRail(6, 50);
    rideWithRail(48, 25);
}

TEST(CharacterCoupling, DynamicDeckSupportsWalkingAndTakeoff) {
    Room room(base);
    const auto view = room.scene.view();
    r::World world(1, budget, {base});
    const auto box = world.create({1, {{r::Box{{4, 2, .3f}}, {}, {1, 0, 0, 0}, 5000}},
                                   {base + D(0, 0, .6)}, {1, 0, 0}});
    CharacterCoupling rider(10, {base + D(-1, 0, .901)});
    const r::Gravity coast{V(0)};
    std::span<const PushRequest> pushes;
    for (int i = 0; i < 120; ++i) {
        for (const auto &push : pushes)
            ASSERT_EQ(world.impulseAt(push.target, push.impulse, push.point), r::ImpulseStatus::applied);
        ASSERT_EQ(world.step(coast, ready).status, r::Status::advanced);
        LocomotionInput input;
        if (i < 20)
            input.move = {1, 0, 0};
        if (i == 30)
            input.jump = true;
        const auto result = rider.step(view, world, gravity, {}, input);
        ASSERT_EQ(result.movement.status, ok) << i;
        pushes = result.pushes;
        const auto &p = world.state(box)->current;
        const D local = glm::inverse(glm::dquat(p.rotation)) * (rider.controller().current().foot - p.center);
        ASSERT_GE(local.z, .3) << i;
        if (i < 30 || i > 100)
            ASSERT_EQ(result.support, box) << i;
        if (i == 30) {
            EXPECT_GT(local.x, -.4);
            EXPECT_EQ(result.movement.action, Action::jumped);
            EXPECT_GT(rider.controller().velocity().z, 4.);
        }
    }
}

TEST(CharacterCoupling, FastBodyCrossingPushesOnceAndProducesCounterImpulse) {
    Room room(base);
    const auto view = room.scene.view();
    r::World world(1, budget, {base});
    const auto ram = world.create({1, {{r::Box{{.1f, 1, 1}}}}, {base + D(-2, 0, 1)}, {240, 0, 0}});
    CharacterCoupling player(1, {base + D(0, 0, .001)});
    ASSERT_EQ(player.step(view, world, gravity, {}, {}).movement.status, ok);
    ASSERT_EQ(world.step(r::Gravity{V(0)}, ready).status, r::Status::advanced);
    const auto result = player.step(view, world, gravity, {}, {});
    ASSERT_EQ(result.movement.status, ok);
    ASSERT_EQ(result.obstruction, Obstruction::blocked);
    ASSERT_EQ(result.pushes.size(), 1u);
    EXPECT_EQ(result.pushes.front().target, ram);
    EXPECT_LT(result.pushes.front().impulse.x, 0);
    const auto p = player.controller().current().foot;
    ASSERT_NEAR(p.x - base.x, 2.361, .0001);
    ASSERT_EQ(player.step(view, world, gravity, {}, {}).movement.status, ok);
    EXPECT_EQ(player.controller().current().foot, p);
}

TEST(CharacterCoupling, ChangingScenesInvalidatesClimbBeforeOldCoverage) {
    Room exterior(base, true), cabin({});
    r::World outside(1, budget, {base}), inside(1, budget);
    CharacterCoupling player(1, {base + D(-.5, 0, .001)});
    const auto start = player.step(exterior.scene.view(), outside, gravity, {}, {.climb = true});
    ASSERT_EQ(start.movement.to, LocomotionState::Mantle);
    const r::LocalGrid grid({base}, {}, {}, {}, {});
    player.enter(grid);
    const auto result = player.step(cabin.scene.view(), inside, r::Gravity(grid, g), {}, {});
    ASSERT_EQ(result.movement.status, ok);
    EXPECT_EQ(result.movement.action, Action::aborted);
    EXPECT_EQ(result.movement.rejection, ClimbRejection::targetChanged);
}

TEST(CharacterCoupling, IncomingPanelStartingInsideSkinCannotPassThrough) {
    Room room(base);
    r::World world(1, budget, {base});
    const auto panel = world.create({1, {{r::Box{{.1f, 1, 1}}}}, {base + D(-.3605, 0, 1)},
                                     {240, 0, 0}, {}, r::Motion::kinematic});
    CharacterCoupling player(1, {base + D(0, 0, .001)});
    ASSERT_EQ(world.step(gravity, ready).status, r::Status::advanced);
    const auto hit = player.step(room.scene.view(), world, gravity, {}, {});
    ASSERT_EQ(hit.movement.status, ok);
    ASSERT_EQ(hit.obstruction, Obstruction::blocked);
    EXPECT_TRUE(hit.pushes.empty());
    EXPECT_GE(player.controller().current().foot.x - world.state(panel)->current.center.x, .36);
}

TEST(CharacterCoupling, RedirectedTransportCannotPassThroughOpposingPanel) {
    Room room(base);
    r::World world(2, budget, {base});
    for (int sign : {-1, 1})
        world.create({sign < 0 ? 1u : 2u, {{r::Box{{.1f, 1, 1}}}},
                      {base + D(sign * 1.5, 0, 1)}, V(-75.f * sign, 0, 0), {}, r::Motion::kinematic});
    CharacterCoupling player(1, {base + D(0, 0, .001)});
    const auto before = player.controller().current();
    ASSERT_EQ(world.step(gravity, ready).status, r::Status::advanced);
    auto result = player.step(room.scene.view(), world, gravity, {}, {});
    EXPECT_EQ(result.movement.status, CharacterStepStatus::trapped);
    EXPECT_EQ(player.controller().current().foot, before.foot);
    EXPECT_EQ(player.locomotion().tick(), 0u);
    EXPECT_TRUE(result.pushes.empty());
}

TEST(CharacterCoupling, DoorCannotCrossPlayerAlreadyInContactSkin) {
    Room room({});
    r::World world(1, budget);
    DoorLeaf door({}, {{.5f, 0, 1}, {.5f, .025f, 1}}, {{.86f, 0, 1}, {.075f, .091f, .05f}});
    CharacterCoupling player(1, {{.5, .2855, .001}});
    auto step = player.step(room.scene.view(), world, gravity, {}, {}, DoorMotion{door, 1.57f});
    ASSERT_EQ(step.movement.status, ok);
    EXPECT_EQ(step.door, DoorStatus::doorBlocked);
    EXPECT_EQ(door.angle(), 0);
    auto reopen = player.step(room.scene.view(), world, gravity, {}, {}, DoorMotion{door, -.6f});
    EXPECT_EQ(reopen.door, DoorStatus::moved);
    EXPECT_EQ(door.angle(), -.6f);
}

TEST(CharacterCoupling, SteppingOntoDynamicBoxDiscardsRejectedSidePush) {
    Room room({});
    r::World world(1, budget);
    const auto step = world.create({1, {{r::Box{{.5f, 1, .09f}}}}, {{.5, 0, .09}}});
    CouplingConfig cfg;
    cfg.locomotion.acceleration = 2000;
    cfg.locomotion.sprint = 21;
    CharacterCoupling player(9, {{-.28, 0, .001}}, cfg);
    auto result = player.step(room.scene.view(), world, gravity, {}, {{1, 0, 0}, Gait::Sprint});
    ASSERT_EQ(result.movement.status, ok);
    ASSERT_EQ(result.support, step);
    ASSERT_EQ(result.obstruction, Obstruction::clear);
    ASSERT_EQ(result.pushes.size(), 1u);
    EXPECT_NEAR(result.pushes.front().impulse.x, 0, .0001);
    EXPECT_LT(result.pushes.front().impulse.z, 0);
}

TEST(CharacterCoupling, PushFromLedgeSpinsUpperEndOfTallBox) {
    Room room({});
    const auto view = room.scene.view();
    r::World world(2, budget);
    world.create({1, {{r::Box{{1, 1, .6f}}}}, {{-1.02, 0, .6}}, {}, {}, r::Motion::fixed});
    const auto tower = world.create({2, {{r::Box{{.12f, .5f, 1.f}}}}, {{.12, 0, 1}}});
    CharacterCoupling player(8, {{-.264, 0, 1.201}});
    const auto result = player.step(view, world, gravity, {}, {{1, 0, 0}});
    ASSERT_EQ(result.movement.status, ok);
    ASSERT_EQ(result.pushes.size(), 1u);
    const auto &push = result.pushes.front();
    EXPECT_GT(push.point.z, 1.4);
    ASSERT_EQ(push.target, tower);
    ASSERT_EQ(world.impulseAt(tower, push.impulse, push.point), r::ImpulseStatus::applied);
    EXPECT_GT(world.state(tower)->spin.y, 0.);
    ASSERT_EQ(world.step(gravity, view).status, r::Status::advanced);
    EXPECT_GT(world.state(tower)->current.rotation.y, 0.);
}

TEST(CharacterCoupling, BoundariesFailBeforeAnyMissingCoverage) {
    r::StaticTable missing(r::Grid{D(-10), 20, {1, 1, 1}}, 1);
    r::World world(1, budget);
    CharacterCoupling player(1, {});
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    const DoorBox box{{.5f, 0, 1}, {.5f, .025f, 1}};
    DoorLeaf leaf({}, box, box);
    EXPECT_THROW({ auto s = player.step(missing.view(), world, gravity, {}, {.yaw = nan}, DoorMotion{leaf, 1});
                   EXPECT_EQ(s.movement.status, ok); }, std::invalid_argument);
    EXPECT_THROW({ auto s = player.step(missing.view(), world, gravity, {}, {}, DoorMotion{leaf, nan});
                   EXPECT_EQ(s.movement.status, ok); }, std::invalid_argument);
    EXPECT_THROW(DoorLeaf({}, box, box, nan), std::invalid_argument);
    EXPECT_THROW(CharacterCoupling(1, {}, {.mass = 0}), std::invalid_argument);
    EXPECT_THROW({ auto s = world.impulseAt({}, {}, {}); EXPECT_EQ(s, r::ImpulseStatus::applied); },
                 std::invalid_argument);
    const r::LocalGrid grid({}, {}, {}, {}, {});
    EXPECT_THROW(player.leave(grid), std::logic_error);
    player.enter(grid);
    EXPECT_THROW(player.enter(grid), std::logic_error);
    EXPECT_EQ(player.locomotion().tick(), 0u);
}
} // namespace
