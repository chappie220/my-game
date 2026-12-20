#include "engine/physics/vehicle_controller.hpp"
#include <gtest/gtest.h>
#include <iostream>
#include <random>

namespace {
namespace p = omg::physics;
namespace r = p::rigid;
namespace v = p::vehicle;
using D = glm::dvec3;
using V = glm::vec3;
struct Street {
    r::World world{6, {128, 512, 1536, 128}};
    p::CharacterCoupling driver{42, {{-.35, 1.51, .001}}};
    v::VehicleSystem fleet{world};
    r::Gravity g{V(0, 0, -9.81f)};
    r::StaticTable table{r::Grid{D(-32), 64, {1, 1, 1}}, 2};
    v::VehicleHandle car;
    unsigned epoch{}, boards{}, exits{};
    int lastDoor = -1;
    void change(r::Command command) {
        r::PagePair pages(1);
        ++epoch;
        ASSERT_EQ(r::seal(pages, {epoch, epoch, {&command, 1}}), r::Publish::accepted);
        ASSERT_EQ(r::commit(table, pages, epoch), r::Commit::applied);
        table.reclaim();
    }
    void mount(unsigned generation, double grade = 0, double edge = 32, bool barrier = false) {
        D a(-32, -32, -32 * grade), b(32, -32, 32 * grade), c(32, edge, 32 * grade),
            d(-32, edge, -32 * grade);
        std::vector<r::WorldTriangle> faces{{a, b, c, 1}, {a, c, d, 2}};
        if (barrier) {
            D m(10, -8, 0), n(10, 8, 0), up(0, 0, 4);
            faces.push_back({m, n + up, n, 3});
            faces.push_back({m, m + up, n + up, 4});
        }
        change(r::Mount{{0, generation}, r::cook({1, 200}, generation, {}, faces)});
    }
    explicit Street(float speed = 0, double grade = 0, bool barrier = false) {
        mount(1, grade, 32, barrier);
        auto q = glm::angleAxis(-float(std::atan(grade)), V(0, 1, 0));
        car = fleet.spawn({11, v::electricSedan(), {glm::dquat(q) * D(0, 0, .54), q}, {speed, 0, 0}});
        if (!speed)
            fleet.setInput(car, {.handbrake = true});
        driver = p::CharacterCoupling(42, {{-.35, 1.51, .001 - .35 * grade}});
    }
    auto board() { return fleet.board(car, 0, driver, table.view(), g); }
    auto exit() { return fleet.exit(car, 0, table.view(), g); }
    const auto &state() const { return fleet.current(car); }
    void ticks(int n) {
        auto view = table.view();
        for (int tick = 0; tick < n; ++tick) {
            const auto before = state().doors;
            ASSERT_EQ(fleet.step(g, view), v::StepStatus::advanced) << tick;
            for (unsigned i = 0; i < 4; ++i)
                ASSERT_LE(std::abs(before[i] - state().doors[i]), 2.8f / 60 + .00001f);
            for (auto &e : fleet.events()) {
                if (std::holds_alternative<v::BoardEvent>(e))
                    ++boards;
                if (auto *out = std::get_if<v::DisembarkEvent>(&e)) {
                    ++exits;
                    lastDoor = int(out->door);
                }
            }
        }
    }
    void wall(double y) {
        world.create({y > 0 ? 17u : 18u, {{r::Box{{4, .05f, 1}}}}, {{0, y, 1}}, {}, {}, r::Motion::fixed});
    }
};
TEST(VehicleCoupling, ThousandObstructedTransfersCheckSupportAndBothSides) {
    std::mt19937 rng(8179);
    unsigned blocked = 0, alternative = 0, regular = 0;
    for (unsigned i = 0; i < 1000; ++i) {
        SCOPED_TRACE(i);
        const auto kind = i % 8;
        const double jitter = (rng() % 100) * .001;
        double grade = kind == 6 ? .035 + jitter * .45 : 0;
        Street t(0, grade);
        ASSERT_EQ(t.board(), v::BoardStatus::opening);
        ASSERT_NO_FATAL_FAILURE(t.ticks(54));
        ASSERT_TRUE(t.driver.seated());
        ASSERT_EQ(t.boards, 1u);
        ASSERT_EQ(t.state().doors[0], 0);
        if (kind == 0 || kind == 2)
            t.wall(1.11 + jitter);
        if (kind == 1 || kind == 2)
            t.wall(-1.11 - jitter);
        if (kind == 3) {
            t.change(r::Unmount{{0, 1}, {1, 200}});
            t.mount(2, 0, 1.05 + jitter);
        }
        if (kind == 4)
            t.world.create({14, {{r::Box{{.22f, .25f, .45f}}}}, {{-.35, 1.51 + jitter, .451}}});
        if (kind == 5)
            t.world.create(
                {15, {{r::Box{{4, .06f, .13f}}}}, {{0, 1.32 + jitter, .21}}, {}, {}, r::Motion::fixed});
        const auto status = t.exit();
        if (kind == 2) {
            ASSERT_EQ(status, v::DisembarkStatus::allExitsBlocked);
            ASSERT_NO_FATAL_FAILURE(t.ticks(2));
            ASSERT_TRUE(t.driver.seated());
            ASSERT_EQ(t.exits, 0u);
            ++blocked;
            continue;
        }
        ASSERT_EQ(status, v::DisembarkStatus::opening);
        ASSERT_NO_FATAL_FAILURE(t.ticks(54));
        ASSERT_EQ(t.exits, 1u);
        ASSERT_FALSE(t.driver.seated());
        const bool alternate = kind == 0 || kind == 3 || kind == 4 || kind == 5;
        ASSERT_EQ(t.lastDoor, alternate ? 1 : 0);
        const D foot = t.driver.controller().current().foot;
        ASSERT_GT(foot.y * (alternate ? -1. : 1.), 1.24);
        ASSERT_NEAR(foot.z, grade * foot.x, .004);
        auto moved = t.fleet.walkOutside(t.driver, t.table.view(), t.g, {}, {});
        ASSERT_EQ(moved.movement.status, p::CharacterStepStatus::advanced);
        ASSERT_EQ(t.driver.controller().support(), p::Support::grounded);
        ASSERT_LT(glm::distance(foot, t.driver.controller().current().foot), .004);
        if (alternate)
            ++alternative;
        else
            ++regular;
    }
    std::cout << "blocked=" << blocked << " alternative=" << alternative << " preferred=" << regular
              << '\n';
}
TEST(VehicleCoupling, SweptPostBystanderAndLateObstruction) {
    Street t;
    p::CharacterCoupling walker(91, {{.22, 1.50, .001}});
    t.fleet.pedestrians({&walker, 1});
    EXPECT_EQ(t.board(), v::BoardStatus::doorBlocked);
    t.fleet.pedestrians({});
    ASSERT_EQ(t.board(), v::BoardStatus::opening);
    ASSERT_NO_FATAL_FAILURE(t.ticks(4));
    ASSERT_LT(t.state().doors[0], -.1f);
    auto post = t.world.create(
        {91, {{r::Box{{.035f, .035f, .90f}}}}, {{.22, 1.47, .90}}, {}, {}, r::Motion::fixed});
    ASSERT_NO_FATAL_FAILURE(t.ticks(10));
    EXPECT_EQ(t.state().doors[0], 0);
    EXPECT_EQ(t.boards, 0u);
    EXPECT_FALSE(t.driver.seated());
    EXPECT_EQ(t.board(), v::BoardStatus::doorBlocked);
    t.world.destroy(post);
    EXPECT_EQ(t.board(), v::BoardStatus::opening);
}
TEST(VehicleCoupling, PendingMidArcFreezesAndPublishesOnlyOnce) {
    Street t;
    ASSERT_EQ(t.board(), v::BoardStatus::opening);
    ASSERT_NO_FATAL_FAILURE(t.ticks(9));
    auto a = t.state();
    p::WaterQuery pending = [](D, V, std::uint64_t) -> p::WaterResult { return p::Pending{}; };
    for (unsigned i = 0; i < 600; ++i) {
        ASSERT_EQ(t.fleet.step(t.g, t.table.view(), {}, pending), v::StepStatus::waitingForCoverage);
        ASSERT_TRUE(t.fleet.events().empty());
        ASSERT_EQ(v::interpolate(t.fleet.previous(t.car), t.state(), .5).doors, a.doors);
        ASSERT_FALSE(t.driver.seated());
    }
    ASSERT_NO_FATAL_FAILURE(t.ticks(48));
    EXPECT_EQ(t.boards, 1u);
    t.change(r::Unmount{{0, 1}, {1, 200}});
    EXPECT_EQ(t.exit(), v::DisembarkStatus::waitingForCoverage);
    t.mount(2);
    ASSERT_EQ(t.exit(), v::DisembarkStatus::opening);
    ASSERT_NO_FATAL_FAILURE(t.ticks(4));
    t.change(r::Unmount{{0, 2}, {1, 200}});
    ASSERT_EQ(t.fleet.step(t.g, t.table.view()), v::StepStatus::waitingForCoverage);
    ASSERT_TRUE(t.driver.seated());
    ASSERT_TRUE(t.fleet.events().empty());
    t.mount(3);
    ASSERT_NO_FATAL_FAILURE(t.ticks(55));
    EXPECT_EQ(t.exits, 1u);
}
TEST(VehicleCoupling, PolicyDriverFocusSeatLifetimeAndHighSpeedRefusal) {
    Street t;
    p::CharacterCoupling rider(52, {{-.35, -1.51, .001}});
    auto deny = [](void *, v::VehicleHandle, p::BodyId, unsigned) { return false; };
    t.fleet.hooks({nullptr, deny, deny});
    EXPECT_EQ(t.board(), v::BoardStatus::policyDenied);
    EXPECT_EQ(t.fleet.board(t.car, 12, rider, t.table.view(), t.g), v::BoardStatus::invalidSeat);
    t.fleet.hooks({nullptr, nullptr, deny});
    ASSERT_EQ(t.board(), v::BoardStatus::opening);
    EXPECT_EQ(t.board(), v::BoardStatus::seatOccupied);
    EXPECT_EQ(t.fleet.board(t.car, 1, t.driver, t.table.view(), t.g), v::BoardStatus::busy);
    ASSERT_EQ(t.fleet.board(t.car, 1, rider, t.table.view(), t.g), v::BoardStatus::opening);
    EXPECT_EQ(t.fleet.drive(t.car, 42, {}), v::CommandStatus::notDriver);
    ASSERT_NO_FATAL_FAILURE(t.ticks(55));
    ASSERT_EQ(t.boards, 2u);
    EXPECT_EQ(t.exit(), v::DisembarkStatus::policyDenied);
    EXPECT_EQ(t.fleet.drive(t.car, 52, {}), v::CommandStatus::notDriver);
    EXPECT_EQ(t.fleet.drive(t.car, 42, {}), v::CommandStatus::applied);
    v::VehicleCommandBuffer commands(1);
    auto &despawn = commands.push(t.car, v::Destroy{});
    t.fleet.consume(commands);
    EXPECT_EQ(despawn.status, v::CommandStatus::occupied);
    t.fleet.hooks({.modifyInput = [](void *, v::VehicleHandle, v::VehicleInput i) {
        i.throttle = .9f;
        return i;
    }});
    ASSERT_NO_FATAL_FAILURE(t.ticks(50));
    ASSERT_GT(t.state().velocity.x, 1.5);
    EXPECT_EQ(t.exit(), v::DisembarkStatus::movingTooFast);
    EXPECT_TRUE(rider.seated());
    auto s = v::electricSedan();
    EXPECT_LT(glm::length(rider.controller().current().foot - t.state().pose.center -
                          glm::dquat(t.state().pose.rotation) * D(s.seats[1].position - s.com)),
              .00001);
}
TEST(VehicleCoupling, RejectedSeatGeometryAndTenThousandRecycledHandles) {
    auto s = v::electricSedan();
    s.doors[0].angle *= -1;
    EXPECT_THROW(v::validate(s), std::invalid_argument);
    s = v::electricSedan();
    s.seats[0].door = 17;
    EXPECT_THROW(v::validate(s), std::invalid_argument);
    Street t;
    v::VehicleCommandBuffer queue(2);
    for (int i = 0; i < 10000; ++i) {
        auto stale = t.car;
        queue.clear();
        queue.push(stale, v::Destroy{});
        auto &cmd = queue.push({}, v::Spawn{11, v::electricSedan(), {{0, 0, .54}}});
        t.fleet.consume(queue);
        ASSERT_EQ(cmd.status, v::CommandStatus::applied);
        ASSERT_EQ(t.fleet.board(stale, 0, t.driver, t.table.view(), t.g), v::BoardStatus::staleHandle);
        ASSERT_EQ(t.fleet.exit(stale, 0, t.table.view(), t.g), v::DisembarkStatus::staleHandle);
        ASSERT_EQ(t.fleet.drive(stale, 42, {}), v::CommandStatus::staleHandle);
        t.car = cmd.target;
    }
}
TEST(VehicleCoupling, ImpactsUseRealSolverImpulsePointAndApproachVelocity) {
    for (int kind = 0; kind < 3; ++kind) {
        Street t(15, 0, kind == 2);
        if (kind == 0)
            t.world.create({18,
                            {{r::Box{{.17f, 12, 1}}}},
                            {{10, 0, 1}, glm::angleAxis(.32f, V(0, 0, 1))},
                            {},
                            {},
                            r::Motion::fixed});
        if (kind == 1)
            t.world.create({3, {{r::Box{{.5f, .5f, .5f}}, {}, {1, 0, 0, 0}, 250}}, {{10, 0, .51}}});
        t.fleet.setInput(t.car, {.throttle = .15f});
        bool hit = false;
        for (int i = 0; i < 42 && !hit; ++i) {
            ASSERT_NO_FATAL_FAILURE(t.ticks(1));
            for (const auto &event : t.fleet.events()) {
                auto impact = std::get_if<v::CollisionEvent>(&event);
                ASSERT_TRUE(impact);
                EXPECT_EQ(impact->vehicle, t.car);
                EXPECT_EQ(impact->other, kind == 0 ? 18u : kind == 1 ? 3u : 200u);
                EXPECT_EQ(impact->otherMotion, kind == 1 ? r::Motion::dynamic : r::Motion::fixed);
                EXPECT_EQ(impact->streamed, kind == 2);
                EXPECT_GT(impact->point.x, 9);
                EXPECT_LT(impact->point.x, 11);
                EXPECT_GT(impact->normal.x, .8f);
                EXPECT_GT(glm::dot(impact->relativeVelocity, impact->normal), 10);
                EXPECT_GT(impact->impulse, 100);
                float sum = 0;
                for (auto &row : t.world.impacts())
                    if (row.a == 11 || (!row.streamed && row.b == 11))
                        sum += row.impulse;
                EXPECT_FLOAT_EQ(sum, impact->impulse);
                hit = true;
            }
        }
        EXPECT_TRUE(hit) << kind;
    }
}
TEST(VehicleCoupling, PedestrianPushAndIncomingChassisStaySeparated) {
    for (float speed : {0.f, 4.f}) {
        Street t(speed);
        p::CharacterCoupling walker(70, {{3, 0, .001}});
        bool blocked = false;
        for (int i = 0; i < 35; ++i) {
            const auto result =
                t.fleet.walkOutside(walker, t.table.view(), t.g, {}, {.move = {speed ? 0.f : -1.f, 0, 0}});
            ASSERT_EQ(result.movement.status, p::CharacterStepStatus::advanced) << i;
            double budget = 0;
            for (auto &push : result.pushes) {
                EXPECT_EQ(push.target, t.fleet.chassis(t.car));
                budget += glm::length(push.impulse);
                blocked = true;
            }
            EXPECT_LE(budget, 20.001);
            const auto delta = walker.controller().current().foot - t.state().pose.center;
            ASSERT_GT(delta.x, 2.37) << i;
            ASSERT_NO_FATAL_FAILURE(t.ticks(1));
        }
        EXPECT_TRUE(blocked);
        if (speed == 0)
            EXPECT_LT(glm::length(t.state().velocity), .25f);
        else
            EXPECT_GT(walker.controller().current().foot.x, 4.);
    }
}
TEST(VehicleCoupling, SameSideTransfersCannotSweepEachOthersLanding) {
    Street t;
    auto spec = v::electricSedan();
    spec.doors[0].hinge.y = .01f;
    EXPECT_THROW(v::validate(spec), std::invalid_argument);
    p::CharacterCoupling rear(47, {{-1.43, 1.51, .001}});
    auto boardRear = [&] { return t.fleet.board(t.car, 2, rear, t.table.view(), t.g); };
    ASSERT_EQ(t.board(), v::BoardStatus::opening);
    EXPECT_EQ(boardRear(), v::BoardStatus::busy);
    ASSERT_NO_FATAL_FAILURE(t.ticks(28));
    EXPECT_EQ(boardRear(), v::BoardStatus::busy);
    ASSERT_NO_FATAL_FAILURE(t.ticks(26));
    ASSERT_EQ(boardRear(), v::BoardStatus::opening);
    ASSERT_NO_FATAL_FAILURE(t.ticks(54));
    ASSERT_TRUE(rear.seated());
    ASSERT_EQ(t.exit(), v::DisembarkStatus::opening);
    ASSERT_EQ(t.fleet.exit(t.car, 2, t.table.view(), t.g), v::DisembarkStatus::opening);
    ASSERT_NO_FATAL_FAILURE(t.ticks(26));
    EXPECT_EQ(t.exits, 2u);
    EXPECT_LT(rear.controller().current().foot.y, -1.25);
    EXPECT_GT(t.driver.controller().current().foot.y, 1.25);
}
TEST(VehicleCoupling, LastTickMovingBoxCancelsUnsafeExit) {
    Street t;
    ASSERT_EQ(t.board(), v::BoardStatus::opening);
    ASSERT_NO_FATAL_FAILURE(t.ticks(54));
    ASSERT_EQ(t.exit(), v::DisembarkStatus::opening);
    ASSERT_NO_FATAL_FAILURE(t.ticks(25));
    ASSERT_EQ(t.state().seats[0].state, v::OccupantState::OpeningToExit);
    auto box = t.world.create(
        {19, {{r::Box{{.18f, .18f, .4f}}}}, {{-.35, 2.04, .48}}, {0, -12, 0}, {}, r::Motion::kinematic});
    ASSERT_NO_FATAL_FAILURE(t.ticks(1));
    EXPECT_LT(t.world.state(box)->current.center.y, 1.90);
    EXPECT_EQ(t.state().seats[0].state, v::OccupantState::Seated);
    EXPECT_TRUE(t.driver.seated());
    EXPECT_EQ(t.exits, 0u);
}
TEST(VehicleCoupling, FrozenPushingNeverChargesAFutureImpulse) {
    Street t;
    p::WaterQuery pending = [](D, V, std::uint64_t) -> p::WaterResult { return p::Pending{}; };
    t.fleet.setInput(t.car, {});
    p::PushRequest push{0, 99, t.fleet.chassis(t.car), t.state().pose.center, {1, 0, 0}, {20, 0, 0}};
    for (unsigned i = 0; i < 600; ++i) {
        push.tick = i;
        ASSERT_EQ(t.fleet.push(push), v::CommandStatus::applied);
        ASSERT_EQ(t.fleet.step(t.g, t.table.view(), {}, pending), v::StepStatus::waitingForCoverage);
    }
    ASSERT_NO_FATAL_FAILURE(t.ticks(1));
    Street control;
    control.fleet.setInput(control.car, {});
    ASSERT_NO_FATAL_FAILURE(control.ticks(1));
    EXPECT_EQ(t.state().velocity, control.state().velocity);
    EXPECT_EQ(t.state().spin, control.state().spin);
    for (int i = 0; i < 100; ++i)
        ASSERT_EQ(t.fleet.push(push), v::CommandStatus::applied);
    ASSERT_NO_FATAL_FAILURE(t.ticks(1));
    EXPECT_LE(t.state().velocity.x, 20.f / 1650 + .00001f);
    push.target = t.world.create({27, {{r::Box{{.1f, .1f, .1f}}}}, {{0, 5, .1}}});
    EXPECT_EQ(t.fleet.push(push), v::CommandStatus::notVehicle);
    t.world.destroy(push.target);
    EXPECT_EQ(t.fleet.push(push), v::CommandStatus::staleHandle);
}
TEST(VehicleCoupling, OffCentreRoofLoad) {
    Street t;
    auto spec = v::electricSedan();
    auto top = double(spec.half.z) - spec.com.z;
    const auto cargo = t.world.create(
        {31, {{r::Box{{.25f, .25f, .25f}}, {}, {1, 0, 0, 0}, 192.f}}, {{1.45, 0, .54 + top + .25}}});
    double transferred = 0;
    for (int i = 0; i < 120; ++i) {
        ASSERT_EQ(t.fleet.step(t.g, t.table.view()), v::StepStatus::advanced) << i;
        for (const auto &event : t.fleet.events()) {
            auto &hit = std::get<v::CollisionEvent>(event);
            ASSERT_EQ(hit.other, 31u);
            transferred += hit.impulse;
        }
    }
    EXPECT_NEAR(t.world.state(cargo)->current.center.z, .54 + top + .25, .03);
    EXPECT_NEAR(transferred, 24 * 9.81 * 2, 15.);
}
} // namespace
