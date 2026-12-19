#include "engine/physics/character_obstacles.hpp"
#include "engine/physics/interior_motion.hpp"

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <numbers>

namespace {
using namespace omg::physics;
namespace r = omg::physics::rigid;
namespace home = omg::city::home;
using V = glm::vec3;
using D = glm::dvec3;
constexpr r::Budget budget{32, 128, 384, 16};
const r::Gravity gravity(V(0, 0, -9.81f));
const r::CoverageQuery ready = [](const Sweep &) { return Coverage::ready; };
constexpr auto advanced = CharacterStepStatus::advanced;
constexpr LocomotionInput drive{{1, 0, 0}, Gait::Sprint};
constexpr double radius = home::bodyRadius;

void mountFloor(r::StaticTable &table, D base = {}) {
    const auto a = base + D(-8, -8, 0), b = base + D(8, -8, 0);
    const auto c = base + D(8, 8, 0), d = base + D(-8, 8, 0);
    const r::WorldTriangle floor[]{{a, b, c, 1}, {a, c, d, 2}};
    r::Command command = r::Mount{{0, 1}, r::cook({1, 1}, 1, {base}, floor)};
    r::PagePair pages(1);
    ASSERT_EQ(r::seal(pages, {1, 1, {&command, 1}}), r::Publish::accepted);
    ASSERT_EQ(r::commit(table, pages, 1), r::Commit::applied);
}

r::Body cube(BodyId id, D center, float density = 1) {
    return {id, {{r::Box{V(.5f)}, {}, {1, 0, 0, 0}, density}}, {center}};
}

TEST(CharacterCoupling, TwelveLightCratesAndBoundedContactBatch) {
    r::StaticTable table(r::Grid{D(-16), 32, {1, 1, 1}}, 1);
    mountFloor(table);
    const auto view = table.view();
    r::World world(16, budget, {});
    std::array<r::BodyHandle, 12> crates;
    for (unsigned i = 0; i < crates.size(); ++i)
        crates[i] = world.create({i + 1, {{r::Box{{.1f, .1f, .049f}}}}, {{.1, 0, .32 + .1 * i}}});
    CouplingConfig cfg;
    CharacterCoupling player(42, {{-.264, 0, .001}}, cfg);
    const auto result = player.step(view, world, gravity, {}, drive);
    ASSERT_EQ(result.movement.status, advanced);
    ASSERT_EQ(result.obstruction, Obstruction::blocked);
    ASSERT_FALSE(result.pushes.empty());
    ASSERT_LE(player.controller().current().foot.x, -radius);
    // A coplanar row stops the real slide on its first plane. Exercise all
    // twelve independent contacts in the very same accumulator as well.
    namespace cd = character_detail;
    std::array<PushRequest, 12> batch;
    cd::Interactions ctx{world, cfg, 42, 0, batch, {}, {}};
    cd::Motor motor{view, cfg.locomotion.body, {}, .707f, 1.8f, &ctx};
    const auto strike = [&](r::BodyHandle h, float y) {
        const auto &s = *world.state(h);
        return cd::record(ctx, motor, {0, {-1, 0, 0}, {0, y, float(s.current.center.z)}, false,
                                      cd::BodySource{s, 1.f / .00392f}}, {2, 0, 0});
    };
    for (auto h : crates)
        ASSERT_EQ(strike(h, 0), advanced);
    ASSERT_EQ(ctx.count, batch.size());
    EXPECT_EQ(strike(crates[0], 0), advanced);
    EXPECT_EQ(strike(crates[0], .02f), CharacterStepStatus::pushCapacity);
    float total = 0;
    for (unsigned i = 0; i < batch.size(); ++i) {
        EXPECT_EQ(batch[i].target, crates[i]);
        total += glm::length(batch[i].impulse);
    }
    EXPECT_NEAR(total, 24.f / (1.f / cfg.mass + 1.f / .00392f), 1.e-6f);
    EXPECT_LE(total, cfg.maxPushForce * cfg.locomotion.body.fixedDelta);
}

enum class Crate { light, heavy, braced, compound, sleeping };

TEST(CharacterCoupling, ThousandDeferredPushesRespectMassCapAndWakeSleepingIsland) {
    const D base(1.e7, -1.e7, 1.e7);
    r::StaticTable table(r::Grid{base - D(16), 32, {1, 1, 1}}, 1);
    mountFloor(table, base);
    const auto view = table.view();
    CouplingConfig cfg;
    cfg.maxPushForce = 120;
    const auto dt = cfg.locomotion.body.fixedDelta;
    const float cap = cfg.maxPushForce * dt;
    unsigned count = 0;
    for (auto kind : {Crate::light, Crate::heavy, Crate::braced, Crate::compound, Crate::sleeping}) {
        for (int n = 0; n < 200; ++n) {
            SCOPED_TRACE(testing::Message() << "case " << int(kind) << ", trial " << n);
            r::World world(4, budget, {base});
            const float density = kind == Crate::heavy || kind == Crate::braced ? 10000.f : 1.f;
            auto box = cube(2, base + D(.5, 0, .5), density);
            if (kind == Crate::compound)
                box.parts = {{r::Box{{.5f, .25f, .5f}}, {0, -.25f, 0}},
                             {r::Box{{.5f, .25f, .5f}}, {0, .25f, 0}}};
            const auto body = world.create(box);
            std::optional<r::BodyHandle> upper;
            if (kind == Crate::braced || kind == Crate::sleeping)
                world.create({1, {{r::Box{{5, 5, .5f}}}}, {base - D(0, 0, .5)}, {}, {}, r::Motion::fixed});
            if (kind == Crate::braced)
                world.create({3, {{r::Box{{.5f, 2, 2}}}}, {base + D(1.5, 0, 1)}, {}, {}, r::Motion::fixed});
            if (kind == Crate::sleeping) {
                world.execution({1, true});
                upper = world.create(cube(3, base + D(.5, 0, 1.5)));
                for (int tick = 0; tick < 60; ++tick)
                    ASSERT_EQ(world.step(gravity, ready).status, r::Status::advanced);
                ASSERT_TRUE(world.sleeping(body) && world.sleeping(*upper));
                ASSERT_EQ(world.island(body), world.island(*upper));
            }
            const auto y = .08 + n * .001;
            CharacterCoupling player(42, {base + D(-.264, y, .001)}, cfg);
            const auto result = player.step(view, world, gravity, {}, drive);
            ASSERT_EQ(result.movement.status, advanced);
            ASSERT_EQ(result.obstruction, Obstruction::blocked);
            ASSERT_LE(player.controller().current().foot.x - base.x, -radius);
            ASSERT_EQ(world.state(body)->velocity, V(0));
            ASSERT_EQ(world.state(body)->spin, V(0));
            if (upper)
                ASSERT_TRUE(world.sleeping(*upper) && world.sleeping(body));
            ASSERT_FALSE(result.pushes.empty());
            for (const auto &request : result.pushes) {
                ASSERT_EQ(request.character, 42u);
                ASSERT_EQ(request.tick, 0u);
                ASSERT_TRUE(request.target == body || (upper && request.target == *upper));
                ASSERT_NEAR(request.point.x, base.x, .0015);
                ASSERT_GT(request.normal.x, .999);
                ASSERT_GT(request.impulse.x, 0);
                ASSERT_LE(glm::length(request.impulse), cap + 1.e-6f);
                if (kind == Crate::light || kind == Crate::heavy) {
                    const float closing = cfg.locomotion.acceleration * dt;
                    const float reduced = 1 / (1 / cfg.mass + 1 / density);
                    ASSERT_NEAR(request.impulse.x, std::min(cap, reduced * closing), .0001);
                }
                ASSERT_EQ(world.impulseAt(request.target, request.impulse, request.point),
                          r::ImpulseStatus::applied);
                if (upper)
                    ASSERT_TRUE(!world.sleeping(body) && !world.sleeping(*upper));
            }
            if (!upper) {
                ASSERT_EQ(result.pushes.size(), 1u);
                ASSERT_NEAR(world.state(body)->velocity.x, result.pushes.front().impulse.x / density, 1.e-5);
            }
            const auto step = world.step(gravity, ready);
            ASSERT_EQ(step.status, r::Status::advanced);
            if (upper)
                ASSERT_EQ(step.active, 2u);
            if (kind == Crate::braced) {
                ASSERT_LE(world.state(body)->current.center.x - base.x, .50001);
                ASSERT_LE(player.controller().current().foot.x + radius,
                          world.state(body)->current.center.x - .5);
                ASSERT_GT(step.contacts, 0u);
            }
            if (kind == Crate::light)
                ASSERT_GT(world.state(body)->current.center.x - base.x, .5);
            ++count;
        }
    }
    EXPECT_EQ(count, 1000u);
}

TEST(CharacterCoupling, OffCenterImpulseUsesWorldInertiaAndRejectsRecycledSlot) {
    const D center(1.e7, 5., -1.e7);
    r::World world(2, budget, {center});
    const auto rotation = glm::angleAxis(std::numbers::pi_v<float> / 2, V(0, 0, 1));
    const auto tower = world.create({1, {{r::Box{{.5f, .25f, 1.f}}}}, {center, rotation}});
    const D high = center + D(-.25, 0, .75);
    ASSERT_EQ(world.impulseAt(tower, {2, 0, 0}, high), r::ImpulseStatus::applied);
    // 1 kg, world y is body x, Ixx = m * (0.5^2 + 2^2) / 12.
    EXPECT_EQ(world.state(tower)->velocity, V(2, 0, 0));
    EXPECT_NEAR(world.state(tower)->spin.y, 1.5 * 12. / 4.25, 1.e-5);
    ASSERT_EQ(world.step(gravity, ready).status, r::Status::advanced);
    EXPECT_GT(world.state(tower)->current.rotation.x, 0);
    world.destroy(tower);
    const auto replacement = world.create(cube(2, center));
    ASSERT_EQ(tower.slot, replacement.slot);
    ASSERT_NE(tower.generation, replacement.generation);
    EXPECT_EQ(world.impulseAt(tower, {2, 0, 0}, high), r::ImpulseStatus::staleHandle);
    EXPECT_EQ(world.state(replacement)->velocity, V(0));
    EXPECT_EQ(world.state(replacement)->spin, V(0));
    constexpr auto nan = std::numeric_limits<float>::quiet_NaN();
    EXPECT_THROW({ auto s = world.impulseAt(replacement, {nan, 0, 0}, high); EXPECT_NE(s, r::ImpulseStatus::applied); },
                 std::invalid_argument);
    EXPECT_THROW({ auto s = world.impulseAt(replacement, {}, {nan, 0, 0}); EXPECT_NE(s, r::ImpulseStatus::applied); },
                 std::invalid_argument);
}

TEST(CharacterCoupling, WeightAtFootTiltsFreelyMovingBoard) {
    r::StaticTable table(r::Grid{D(-16), 32, {1, 1, 1}}, 1);
    mountFloor(table);
    r::World world(1, budget);
    const auto board = world.create({1, {{r::Box{{2, 1, .1f}}, {}, {1, 0, 0, 0}, 50}}, {{0, 0, .5}}});
    CharacterCoupling player(42, {{1, 0, .601}});
    const auto step = player.step(table.view(), world, gravity, {}, {});
    ASSERT_EQ(step.movement.status, advanced);
    ASSERT_EQ(step.support, board);
    ASSERT_EQ(step.pushes.size(), 1u);
    const auto &load = step.pushes.front();
    EXPECT_EQ(load.target, board);
    EXPECT_NEAR(load.point.x, 1, .001);
    EXPECT_NEAR(load.point.z, .6, .001);
    EXPECT_LT(load.impulse.z, 0);
    ASSERT_EQ(world.impulseAt(board, load.impulse, load.point), r::ImpulseStatus::applied);
    EXPECT_GT(world.state(board)->spin.y, 0);
}

TEST(CharacterCoupling, AllPrimitiveSweepsSkipTriggersAndDebrisAndPreserveSlide) {
    r::StaticTable table(r::Grid{D(-16), 32, {1, 1, 1}}, 1);
    mountFloor(table);
    std::vector<V> vertices;
    for (int i = 0; i < 8; ++i)
        vertices.emplace_back(i & 1 ? .5f : -.5f, i & 2 ? .5f : -.5f, i & 4 ? .5f : -.5f);
    const r::ConvexHull hull(vertices, {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3},
                                        {0, 2, 3, 1}, {4, 5, 7, 6}});
    const std::array<r::Shape, 4> shapes{r::Ball{.5f}, r::Box{V(.5f)}, r::Capsule{.5f, .25f}, hull};
    for (const auto &shape : shapes) {
        SCOPED_TRACE(shape.index());
        r::World world(3, budget);
        auto sensor = cube(1, {-1, 0, .5});
        sensor.filter.layer = r::Layer::trigger;
        world.create(sensor);
        sensor.id = 2;
        sensor.filter.layer = r::Layer::debris;
        world.create(sensor);
        const auto motion = shape.index() % 2 ? r::Motion::kinematic : r::Motion::fixed;
        const auto stop = world.create({3, {{shape}}, {{.5, 0, .8}}, {}, {}, motion});
        CouplingConfig cfg;
        cfg.locomotion.acceleration = 20000;
        cfg.locomotion.sprint = 180;
        CharacterCoupling player(42, {{-2, 0, 0}}, cfg);
        const auto result = player.step(table.view(), world, gravity, {}, drive);
        ASSERT_EQ(result.movement.status, advanced);
        EXPECT_EQ(result.obstruction, Obstruction::blocked);
        EXPECT_TRUE(result.pushes.empty());
        EXPECT_NEAR(player.controller().current().foot.x, -.261, .0001);
        EXPECT_EQ(world.impulseAt(stop, {1, 0, 0}, {}), r::ImpulseStatus::immovable);
        if (std::holds_alternative<r::Box>(shape) || std::holds_alternative<r::ConvexHull>(shape)) {
            auto along = player.step(table.view(), world, gravity, {}, {{.8f, .6f, 0}, Gait::Sprint});
            ASSERT_EQ(along.movement.status, advanced);
            EXPECT_LE(player.controller().current().foot.x, -radius);
            EXPECT_GT(player.controller().current().foot.y, 1.7);
        }
    }
}

TEST(CharacterCoupling, RigidRecoveryAndLowBeamRejectsExpansionAndClimb) {
    r::StaticTable table(r::Grid{D(-16), 32, {1, 1, 1}}, 1);
    mountFloor(table);
    r::World world(2, budget);
    auto box = cube(1, {.5, 0, .5});
    box.motion = r::Motion::fixed;
    world.create(box);
    CharacterCoupling player(42, {{-.25, 0, 0}});
    auto recovery = player.step(table.view(), world, gravity, {}, {});
    ASSERT_EQ(recovery.movement.status, advanced);
    EXPECT_NEAR(player.controller().current().foot.x, -.261, .0001);
    world.create({2, {{r::Box{{2, 2, .1f}}}}, {{0, 0, 1.5}}, {}, {}, r::Motion::kinematic});
    CharacterCoupling crouched(42, {{-.5, 0, 0}, {0, 0, 1}, {1, 0, 0}, Stance::crouching});
    auto rise = crouched.step(table.view(), world, gravity, {}, {});
    EXPECT_EQ(rise.movement.stanceChange, StanceChange::blockedByCeiling);
    EXPECT_EQ(crouched.controller().current().stance, Stance::crouching);
    auto climb = crouched.step(table.view(), world, gravity, {}, {.climb = true});
    ASSERT_EQ(climb.movement.status, advanced);
    EXPECT_EQ(climb.movement.action, Action::rejected);
}

constexpr DoorBox panel{{.5f, 0, 1}, {.5f, .025f, 1}};
constexpr DoorBox lever{{.86f, 0, 1}, {.075f, .091f, .05f}};

TEST(CharacterCoupling, ThousandDoorSweepsStopAtFirstPanelOrLeverContact) {
    const D base(1.e7, 0, -1.e7);
    r::StaticTable table(r::Grid{base - D(16), 32, {1, 1, 1}}, 1);
    mountFloor(table, base);
    const auto view = table.view();
    r::World world(1, budget);
    double worst = 0;
    for (int i = 0; i < 1000; ++i) {
        SCOPED_TRACE(i);
        const bool handle = (i % 4) >= 2;
        const double sign = i % 2 ? -1. : 1.;
        const float from = sign > 0 ? 0.f : std::numbers::pi_v<float> * .5f;
        const float to = sign > 0 ? std::numbers::pi_v<float> * .5f : 0.f;
        const double dist = (handle ? .87 : .50) + .08 * (i % 97) / 97.;
        const double bearing = .70 + .16 * (i % 71) / 71.;
        const double side = (handle ? lever : panel).half.y;
        const double touch = bearing - sign * std::asin((radius + CharacterConfig{}.skin + side) / dist);
        const D feet = base + D(dist * std::cos(bearing), dist * std::sin(bearing), .001);
        DoorLeaf door({base}, panel, lever, from);
        CharacterCoupling player(42, {feet});
        const auto step = player.step(view, world, gravity, {}, {}, DoorMotion{door, to});
        ASSERT_EQ(step.movement.status, advanced);
        ASSERT_EQ(step.door, DoorStatus::doorBlocked);
        ASSERT_NEAR(door.angle(), touch, .0001);
        ASSERT_GE(dist * std::abs(std::sin(bearing - door.angle())) - side, radius);
        ASSERT_LT(glm::length(player.controller().current().foot - feet), .0001);
        worst = std::max(worst, std::abs(double(door.angle()) - touch));
    }
    RecordProperty("max_angle_error_urad", std::to_string(worst * 1.e6));
}

TEST(CharacterCoupling, DoorEndpointsMatchLegacyPanelAndSpindleBoundaries) {
    const home::Door door{1, 0, 2, {{-.5, -.028, 0}, {.5, .028, 2.17}}, {-.494, .036}};
    const D hinge(door.hinge, 0);
    const auto parts = door.bodies();
    auto box = [&](home::Box b) { return DoorBox{V(b.center() - hinge), V(b.size() * .5)}; };
    r::StaticTable table(r::Grid{D(-16), 32, {1, 1, 1}}, 1);
    mountFloor(table);
    r::World world(1, budget);
    // Approach closed from the opening side. The two offsets straddle both
    // the legacy contact radius and the capsule skin at the closed angle.
    for (auto handle : {false, true}) {
        for (double margin : {-.004, .004}) {
            D p(handle ? door.spindle().x : -.05, parts[handle].lo.y - radius - margin, .001);
            const bool clear = home::doorClear(door, 1, 0, p);
            ASSERT_EQ(clear, margin > 0);
            DoorLeaf leaf({hinge}, box(parts[0]), box(parts[1]), float(door.angle(1)));
            CharacterCoupling player(42, {p});
            const auto result = player.step(table.view(), world, gravity, {}, {}, DoorMotion{leaf, 0});
            ASSERT_EQ(result.movement.status, advanced);
            EXPECT_EQ(result.door == DoorStatus::moved, clear);
            EXPECT_EQ(leaf.angle() == 0, clear);
        }
    }
}

TEST(CharacterCoupling, ClosedLeafBlocksSameTickMovementAndOverheadClearance) {
    r::StaticTable table(r::Grid{D(-16), 32, {1, 1, 1}}, 1);
    mountFloor(table);
    r::World world(1, budget);
    DoorLeaf door({}, panel, lever, 1.5f);
    CharacterCoupling runner(42, {{.5, -.289, .001}});
    const auto move = runner.step(table.view(), world, gravity, {}, {{0, 1, 0}}, DoorMotion{door, 0});
    ASSERT_EQ(move.movement.status, advanced);
    EXPECT_EQ(move.door, DoorStatus::moved);
    EXPECT_EQ(door.angle(), 0);
    EXPECT_LE(runner.controller().current().foot.y, -.025 - radius);
    DoorLeaf elevated({{0, 0, 1.4}}, panel, lever);
    CharacterCoupling low(42, {{.5, 0, .001}, {0, 0, 1}, {1, 0, 0}, Stance::crouching});
    const auto stand = low.step(table.view(), world, gravity, {}, {}, DoorMotion{elevated, 0});
    EXPECT_EQ(stand.movement.stanceChange, StanceChange::blockedByCeiling);
    EXPECT_EQ(low.controller().current().stance, Stance::crouching);
}

TEST(CharacterCoupling, LatePendingOrTrappedCancelsDoorAndCandidatePush) {
    r::StaticTable table(r::Grid{D(-16), 32, {1, 1, 1}}, 1);
    mountFloor(table);
    r::World world(2, budget);
    const auto box = world.create(cube(1, {.5, 0, .5}));
    const D feet(-.264, 0, .001);
    DoorLeaf door({{3, 0, 0}}, panel, lever);
    CharacterCoupling player(42, {feet});
    LocomotionEnvironment missing{[&](D p, V, std::uint64_t) -> WaterResult {
        if (p.x > feet.x + .0001)
            return Pending{};
        return Dry{};
    }};
    const auto pending = player.step(table.view(), world, gravity, missing, drive, DoorMotion{door, 1});
    EXPECT_EQ(pending.movement.status, CharacterStepStatus::waitingForCoverage);
    EXPECT_TRUE(pending.pushes.empty());
    EXPECT_EQ(door.angle(), 0);
    EXPECT_EQ(player.controller().current().foot, feet);
    EXPECT_EQ(player.controller().sample(.5).foot, feet);
    EXPECT_EQ(player.locomotion().tick(), 0u);
    EXPECT_EQ(world.state(box)->velocity, V(0));
    world.create({2, {{r::Box{V(.5f)}}}, {{-.95, 0, .5}}, {}, {}, r::Motion::fixed});
    const auto jammed = player.step(table.view(), world, gravity, {}, drive, DoorMotion{door, 1});
    EXPECT_EQ(jammed.movement.status, CharacterStepStatus::trapped);
    EXPECT_TRUE(jammed.pushes.empty());
    EXPECT_EQ(door.angle(), 0);
    EXPECT_EQ(player.controller().current().foot, feet);
}

TEST(CharacterCoupling, PendingDoorEnvelopeFreezesOtherwiseReadyCharacter) {
    r::StaticTable table(r::Grid{{-8, -8, -8}, 16, {2, 1, 1}}, 2);
    mountFloor(table);
    r::World world(1, budget);
    DoorLeaf door({{7.5, 0, 0}}, panel, lever, 1.55f);
    CharacterCoupling player(42, {{4, 0, .001}});
    const auto result = player.step(table.view(), world, gravity, {}, drive, DoorMotion{door, 0});
    EXPECT_EQ(result.movement.status, CharacterStepStatus::waitingForCoverage);
    EXPECT_EQ(door.angle(), 1.55f);
    EXPECT_EQ(player.locomotion().tick(), 0u);
    EXPECT_EQ(player.controller().current().foot, D(4, 0, .001));
}
} // namespace
