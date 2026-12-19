#include "engine/physics/static_stream.hpp"
#include <atomic>
#include <gtest/gtest.h>
#include <semaphore>
#include <thread>

namespace {
using namespace omg::physics;
using namespace omg::physics::rigid;
using V = glm::vec3;
using D = glm::dvec3;
constexpr Budget budget{256, 512, 1536, 256};
const Gravity earth(V(0, 0, -9.81f));
const CoverageQuery ready = [](const Sweep &) { return Coverage::ready; };

Body floorBody() {
    return {1, {{Box{{128, 128, .5f}}}}, {{0, 0, -.5}}, {}, {}, Motion::fixed};
}
void stack(World &w, unsigned count, unsigned first = 2, double x = 0) {
    for (unsigned k = 0; k < count; ++k)
        w.create({first + k, {{Box{{.5f, .5f, .5f}}}}, {{x, 0, .5 + k}}});
}

TEST(PhysicsIslands, TwentyStoreyColouringAndSleep) {
    World w(21, budget);
    w.execution({4, false, true, 16});
    w.create(floorBody());
    stack(w, 20);
    float peak = 0;
    for (unsigned tick = 0; tick < 3600; ++tick) {
        auto result = w.step(earth, ready);
        ASSERT_EQ(result.status, Status::advanced);
        ASSERT_EQ(result.islands, 1u);
        ASSERT_GE(result.colors, 2u);
        if (tick >= 3000)
            peak = std::max(peak, result.maxDepth);
    }
    RecordProperty("peak_mm", std::to_string(peak * 1000));
    EXPECT_LT(peak, .002f);
    w.execution({4, true});
    Result result{};
    for (int k = 0; k < 120; ++k) {
        result = w.step(earth, ready);
        ASSERT_EQ(result.status, Status::advanced);
    }
    RecordProperty("asleep", int(result.sleeping));
    EXPECT_EQ(result.sleeping, 20u);
    for (auto &s : w.snapshot().bodies.subspan(1))
        EXPECT_EQ(w.island(s.handle), 2u);
    w.impulse(w.snapshot().bodies.back().handle, {10, 0, 0});
    EXPECT_EQ(w.step(earth, ready).active, 20u);
}

TEST(PhysicsIslands, DeterministicAcrossWorkersTenThousandTicks) {
    World one(40, budget), two(40, budget), four(40, budget);
    auto setup = [](World &w, unsigned workers) {
        w.execution({workers, false, true, 8});
        w.create(floorBody());
        for (unsigned i = 0; i < 4; ++i)
            stack(w, i == 0 ? 12 : 4, 2 + 12 * i, i * 3.);
        auto sensor = floorBody();
        sensor.id = 60;
        sensor.filter.layer = Layer::trigger;
        sensor.pose.center.z = .25;
        w.create(sensor);
    };
    setup(one, 1);
    setup(two, 2);
    setup(four, 4);
    std::size_t emitted = 0;
    for (unsigned tick = 0; tick < 10000; ++tick) {
        for (auto w : {&one, &two, &four}) {
            if (tick % 100 == 0)
                w->impulse(w->snapshot().bodies[15].handle, {.0005f, 0, 0});
            auto r = w->step(earth, ready);
            ASSERT_EQ(r.status, Status::advanced) << tick;
            ASSERT_GE(r.colors, 2u);
        }
        auto ref = one.snapshot().bodies;
        emitted += one.triggers().size();
        for (auto w : {&two, &four}) {
            const auto other = w->snapshot().bodies;
            ASSERT_EQ(ref.size(), other.size());
            for (std::size_t i = 0; i < ref.size(); ++i) {
                const auto &a = ref[i], &b = other[i];
                ASSERT_TRUE(a.id == b.id && a.current.center == b.current.center &&
                            a.current.rotation == b.current.rotation && a.velocity == b.velocity &&
                            a.spin == b.spin && a.previous.center == b.previous.center &&
                            a.previous.rotation == b.previous.rotation)
                    << tick << " body " << a.id;
            }
            ASSERT_EQ(one.triggers().size(), w->triggers().size());
            for (std::size_t i = 0; i < w->triggers().size(); ++i) {
                const auto &a = one.triggers()[i], &b = w->triggers()[i];
                ASSERT_TRUE(a.a == b.a && a.b == b.b && a.substep == b.substep) << tick;
            }
        }
    }
    EXPECT_GT(emitted, 0u);
    RecordProperty("events", std::to_string(emitted));
}

TEST(PhysicsIslands, CoreComponentsExcludeSensorsDebrisAndKinematicSupports) {
    World w(5, budget);
    w.execution({4, true});
    auto floor = floorBody();
    floor.motion = Motion::kinematic;
    w.create(floor);
    stack(w, 1, 5, -1);
    stack(w, 1, 3, 1);
    Body bar{7, {{Box{{2, .25f, .25f}}}}, {{0, 0, 1.25}}};
    bar.filter.layer = Layer::debris;
    w.create(bar);
    bar.id = 8;
    bar.motion = Motion::fixed;
    bar.pose.center.z = .5;
    bar.filter.layer = Layer::trigger;
    w.create(bar);
    auto result = w.step(earth, ready);
    ASSERT_EQ(result.status, Status::advanced);
    EXPECT_EQ(result.islands, 3u);
    for (auto &s : w.snapshot().bodies)
        EXPECT_EQ(w.island(s.handle), s.id);
    EXPECT_FALSE(w.triggers().empty());
    EXPECT_THROW(w.execution({3, true}), std::invalid_argument);
}

TEST(PhysicsIslands, SleepRequiresSupportAndEditsWakeInOneTick) {
    World w(4, budget);
    w.execution({2, true});
    auto floor = floorBody();
    floor.motion = Motion::kinematic;
    auto base = w.create(floor);
    stack(w, 2);
    auto body = w.snapshot().bodies.back().handle;
    auto settle = [&] {
        for (int i = 0; i < 120; ++i)
            ASSERT_EQ(w.step(earth, ready).status, Status::advanced);
        ASSERT_TRUE(w.sleeping(body));
    };
    for (unsigned i = 0; i < 29; ++i)
        ASSERT_EQ(w.step(earth, ready).sleeping, 0u);
    settle();
    EXPECT_EQ(w.step(earth, ready).narrowTests, 0u);
    w.setVelocity(base, {0, 0, .01f});
    EXPECT_EQ(w.step(earth, ready).active, 2u);
    w.setVelocity(base, {});
    settle();
    w.replaceShape(body, {{Box{{.5f, .5f, .5f}}}});
    EXPECT_EQ(w.step(earth, ready).active, 2u);
    settle();
    EXPECT_EQ(w.step(Gravity(V(0, 0, -2)), ready).active, 2u);
    settle();
    w.destroy(base);
    EXPECT_EQ(w.step(earth, ready).active, 2u);
    EXPECT_THROW(w.setVelocity(base, {}), std::invalid_argument);
    w.create({9, {{Ball{.1f}}}, {{0, 0, 5}}});
    for (unsigned i = 0; i < 60; ++i)
        EXPECT_EQ(w.step(Gravity(V(0)), ready).sleeping, 0u);
}

TEST(PhysicsIslands, TenThousandBodiesCcdWakesOnlyStruckSleeper) {
    World w(10001, {22000, 24000, 72000, 0});
    w.execution({4, true});
    w.create(floorBody());
    for (unsigned i = 0; i < 9000; ++i)
        w.create({2 + i, {{Ball{.5f}}}, {{double(i % 100) * 2 - 99, double(i / 100) * 2 - 89, .5}}});
    for (unsigned i = 0; i < 999; ++i) {
        Body body{9002 + i, {{Ball{.5f}}}, {{double(i % 100) * 2 - 99, double(i / 100) * 2 + 97, .5}}};
        body.allowSleep = false;
        w.create(body);
    }
    for (unsigned i = 0; i < 60; ++i)
        ASSERT_EQ(w.step(earth, ready).status, Status::advanced);
    ASSERT_EQ(w.step(earth, ready).sleeping, 9000u);
    Body shot{10001, {{Ball{.1f}}}, {{-100.8, -89, .5}}, {100, 0, 0}};
    shot.material.restitution = 1;
    w.create(shot);
    auto result = w.step(earth, ready);
    ASSERT_EQ(result.status, Status::advanced);
    EXPECT_EQ(result.sleeping, 8999u);
    EXPECT_GE(result.toiEvents, 1u);
    EXPECT_GT(w.snapshot().bodies[1].velocity.x, 0.f);
    EXPECT_FALSE(w.sleeping(w.snapshot().bodies[1].handle));
    EXPECT_TRUE(w.sleeping(w.snapshot().bodies[2].handle));
}

TEST(PhysicsIslands, SleepingSupportTenThousandAsyncRevisions) {
    const D origin{1.e7, -1.e7, 1.e7};
    World w(1, budget, {origin, glm::dmat3(1)});
    w.execution({4, true});
    auto h = w.create({9, {{Ball{.5f}}}, {origin + D(0, 0, .5)}});
    const ChunkKey key{1, 7, 0, 0, 0, 0, 0};
    const WorldTriangle floor{origin + D(-3, -3, 0), origin + D(3, -3, 0), origin + D(0, 3, 0), 1};
    StaticTable table(Grid{origin - D(4), 8, {1, 1, 1}}, 2);
    PagePair pages(1);
    std::binary_semaphore request(0), sealed(0);
    std::atomic<bool> finish{};
    std::atomic<unsigned> failures{};
    std::jthread producer([&] {
        for (std::uint64_t epoch = 1;; ++epoch) {
            request.acquire();
            if (finish.load())
                break;
            const Slot slot{0, (epoch + 1) / 2};
            Command command =
                epoch % 2
                    ? Command{Mount{slot, cook(key, slot.generation, {origin, glm::dmat3(1)}, {&floor, 1})}}
                    : Command{Unmount{slot, key}};
            if (seal(pages, {epoch, epoch, {&command, 1}}) != Publish::accepted)
                ++failures;
            if (epoch > 1 && epoch % 2 && table.reclaim() != 1)
                ++failures;
            sealed.release();
        }
        table.reclaim();
    });
    struct Stop {
        std::atomic<bool> &done;
        std::binary_semaphore &signal;
        ~Stop() {
            done.store(true);
            signal.release();
        }
    } stop{finish, request};
    for (unsigned round = 0; round < 10000; ++round) {
        request.release();
        sealed.acquire();
        ASSERT_EQ(commit(table, pages, round * 2 + 1), Commit::applied);
        {
            auto view = table.view();
            auto result = w.step(earth, view);
            ASSERT_EQ(result.status, Status::advanced);
            ASSERT_EQ(result.active, 1u);
            ASSERT_EQ(w.contacts().size(), 1u);
            ASSERT_EQ(w.contacts().front().revision, round + 1);
            for (int tick = 1; tick < 32; ++tick)
                ASSERT_EQ(w.step(earth, view).status, Status::advanced);
            ASSERT_TRUE(w.sleeping(h));
            request.release();
            sealed.acquire();
            ASSERT_EQ(commit(table, pages, round * 2 + 2), Commit::readersActive);
        }
        ASSERT_EQ(commit(table, pages, round * 2 + 2), Commit::applied);
        const auto before = w.snapshot().bodies.front().current.center;
        ASSERT_EQ(w.step(earth, table.view()).status, Status::waitingForCoverage);
        ASSERT_EQ(w.snapshot().bodies.front().current.center, before);
        ASSERT_EQ(before, origin + D(0, 0, .5));
    }
    EXPECT_EQ(failures.load(), 0u);
    RecordProperty("frozen_rounds", 10000);
}

TEST(PhysicsIslands, ChangedFixedShapeAndRejectedWake) {
    World w(4, budget);
    w.execution({2, true});
    w.create(floorBody());
    auto ball = w.create({2, {{Ball{.5f}}}, {{0, 0, .5}}});
    for (unsigned i = 0; i < 60; ++i)
        ASSERT_EQ(w.step(earth, ready).status, Status::advanced);
    ASSERT_TRUE(w.sleeping(ball));
    auto wall = w.create({3, {{Box{{.1f, 1, 1}}}}, {{1, 0, 1}}, {}, {}, Motion::fixed});
    ASSERT_EQ(w.step(earth, ready).sleeping, 1u);
    w.replaceShape(wall, {{Box{{.501f, 1, 1}}}});
    w.reserve({0, 4, 12, 1});
    ASSERT_EQ(w.step(earth, ready).status, Status::insufficientCapacity);
    EXPECT_TRUE(w.sleeping(ball));
    EXPECT_EQ(w.snapshot().bodies[1].current.center, D(0, 0, .5));
    w.reserve(budget);
    auto r = w.step(earth, ready);
    EXPECT_EQ(r.status, Status::advanced);
    EXPECT_EQ(r.active, 1u);
    EXPECT_LT(w.snapshot().bodies[1].velocity.x, 0.f);
}

TEST(PhysicsIslands, FixedSensorUnaffectedByDistantSleep) {
    World w(3, budget);
    w.execution({4, true});
    w.create(floorBody());
    Body sensor{2, {{Ball{.25f}}}, {{3, 0, 0}}, {}, {}, Motion::fixed};
    sensor.filter.layer = Layer::trigger;
    w.create(sensor);
    auto h = w.create({3, {{Ball{.5f}}}, {{0, 0, .5}}});
    for (unsigned i = 0; i < 60; ++i) {
        ASSERT_EQ(w.step(earth, ready).status, Status::advanced);
        ASSERT_EQ(w.triggers().size(), 1u);
    }
    EXPECT_TRUE(w.sleeping(h));
}

TEST(PhysicsIslands, WorkerExceptionRejoinsBeforeNextDispatch) {
    World w(2, budget);
    w.execution({4, true});
    w.create({1, {{Ball{.5f}}}, {{2, 0, 0}}});
    w.create({2, {{Ball{.5f}}}, {{0, 0, 0}}});
    EXPECT_THROW({ [[maybe_unused]] auto r = w.step(Gravity(D(0), 9.8f), ready); }, std::domain_error);
    EXPECT_EQ(w.snapshot().bodies.front().current.center, D(2, 0, 0));
    EXPECT_EQ(w.step(earth, ready).status, Status::advanced);
    w.execution({1, true});
    EXPECT_EQ(w.step(earth, ready).status, Status::advanced);
}

TEST(PhysicsIslands, RedirectedShotWakesEarliestMemberAndRollsBackOnBudget) {
    World w(5, budget);
    w.execution({4, true});
    w.create(floorBody());
    auto target = w.create({2, {{Ball{.5f}}}, {{1.65, 0, .5}}});
    auto other = w.create({3, {{Ball{.5f}}}, {{4, 0, .5}}});
    w.create({4, {{Box{{.05f, 1, 1}}}}, {{0, 0, .5}}, {}, {}, Motion::fixed});
    for (unsigned i = 0; i < 60; ++i)
        ASSERT_EQ(w.step(earth, ready).status, Status::advanced);
    ASSERT_TRUE(w.sleeping(target));
    Body shot{5, {{Ball{.1f}}}, {{.35, 0, .5}}, {-100, 0, 0}};
    shot.material = {0, 0, 1};
    w.create(shot);
    w.configure({1. / 60, 1, 8, 1});
    ASSERT_EQ(w.step(earth, ready).status, Status::ccdBudgetExhausted);
    EXPECT_TRUE(w.sleeping(target));
    EXPECT_EQ(w.snapshot().bodies.back().current.center, D(.35, 0, .5));
    w.configure({});
    auto r = w.step(earth, ready);
    ASSERT_EQ(r.status, Status::advanced);
    EXPECT_EQ(r.toiEvents, 2u);
    EXPECT_FALSE(w.sleeping(target));
    EXPECT_TRUE(w.sleeping(other));
    EXPECT_GT(w.snapshot().bodies[1].velocity.x, 0.f);
}

TEST(PhysicsIslands, ParallelAnchorRefreshOnMultipleSubsteps) {
    World w(17, budget);
    w.execution({4, false});
    w.configure({1. / 60, 4, 2});
    w.create(floorBody());
    for (int i = 0; i < 16; ++i)
        w.create({unsigned(2 + i), {{Ball{.5f}}}, {{2. * i, 0, .5}}});
    for (int k = 0; k < 150; ++k) {
        auto r = w.step(earth, ready);
        ASSERT_EQ(r.status, Status::advanced);
        ASSERT_EQ(r.anchorRefreshes, 48u);
        ASSERT_EQ(r.islands, 16u);
    }
}
} // namespace
