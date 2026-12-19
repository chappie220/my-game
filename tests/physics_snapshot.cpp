#include "engine/memory/counting_resource.hpp"
#include "engine/physics/snapshot_exchange.hpp"
#include "engine/physics/static_stream.hpp"
#include <atomic>
#include <gtest/gtest.h>
#include <latch>
#include <thread>

namespace {
using namespace omg::physics::rigid;
using Lease = SnapshotExchange::Lease;

TEST(PhysicsIslands, SnapshotBackpressurePreservesRetiredGenerations) {
    omg::CountingResource memory;
    {
        EXPECT_THROW(SnapshotExchange(0), std::invalid_argument);
        EXPECT_THROW(SnapshotExchange(4, *std::pmr::null_memory_resource()), std::bad_alloc);
        SnapshotExchange pages(1, memory);
        EXPECT_EQ(std::get<SnapshotUnavailable>(pages.acquire()), SnapshotUnavailable::unpublished);
        World world(2, {2, 2, 6, 2});
        const auto count = memory.allocations();
        const auto old = world.create({10, {{Ball{.5f}}}, {{1.e7, 1, 2}}});
        ASSERT_EQ(pages.publish(world.snapshot()), SnapshotPublish::published);
        auto first = std::get<Lease>(pages.acquire());
        world.destroy(old);
        const auto current = world.create({11, {{Ball{.5f}}}, {{1.e7, 2, 3}}});
        ASSERT_EQ(current.slot, old.slot);
        ASSERT_NE(current.generation, old.generation);
        ASSERT_EQ(pages.publish(world.snapshot()), SnapshotPublish::published);
        auto second = std::get<Lease>(pages.acquire());
        EXPECT_EQ(first.snapshot().bodies.front().handle, old);
        EXPECT_EQ(second.snapshot().bodies.front().handle, current);
        EXPECT_FALSE(world.alive(first.snapshot().bodies.front().handle));

        world.destroy(current);
        ASSERT_EQ(pages.publish(world.snapshot()), SnapshotPublish::published);
        world.create({12, {{Ball{.5f}}}, {{1.e7, 3, 4}}});
        ASSERT_EQ(pages.publish(world.snapshot()), SnapshotPublish::busy);
        // Move assignment returns the old lease to the producer.
        first = std::move(second);
        EXPECT_EQ(first.snapshot().bodies.front().handle, current);
        ASSERT_EQ(pages.publish(world.snapshot()), SnapshotPublish::published);
        world.create({13, {{Ball{.5f}}}, {{1.e7, 4, 5}}});
        ASSERT_EQ(pages.publish(world.snapshot()), SnapshotPublish::insufficientCapacity);
        auto last = std::get<Lease>(pages.acquire());
        ASSERT_EQ(last.snapshot().bodies.size(), 1u);
        EXPECT_EQ(last.snapshot().bodies.front().id, 12u);
        EXPECT_EQ(memory.allocations(), count);
    }
    EXPECT_EQ(memory.liveBytes(), 0u);
}

TEST(PhysicsIslands, ConcurrentReadersNeverObserveHalfPublishedPoses) {
    SnapshotExchange pages(64);
    std::array<State, 64> source{};
    for (auto &s : source) {
        s.id = 1;
        s.current.center.x = 1.;
    }
    ASSERT_EQ(pages.publish({source}), SnapshotPublish::published);
    std::atomic<unsigned> errors{};
    std::latch started(2);
    auto read = [&] {
        {
            auto initial = std::get<Lease>(pages.acquire());
            EXPECT_EQ(initial.snapshot().bodies.front().id, 1u);
            started.count_down();
        }
        for (;;) {
            auto acquired = pages.acquire();
            if (std::holds_alternative<SnapshotUnavailable>(acquired))
                break;
            const auto states = std::get<Lease>(acquired).snapshot().bodies;
            const auto tick = states.front().id;
            for (const auto &state : states)
                if (state.id != tick || state.current.center.x != double(tick))
                    ++errors;
        }
    };
    std::jthread a(read), b(read);
    started.wait();
    for (unsigned tick = 2; tick <= 10001; ++tick) {
        for (auto &s : source) {
            s.id = tick;
            s.current.center.x = double(tick);
        }
        auto result = pages.publish({source});
        while (result == SnapshotPublish::busy) {
            std::this_thread::yield();
            result = pages.publish({source});
        }
        EXPECT_EQ(result, SnapshotPublish::published);
    }
    pages.stop();
    pages.drain();
    a.join();
    b.join();
    EXPECT_EQ(errors.load(), 0u);
}

TEST(PhysicsIslands, StopClosesAdmissionAndDrainsOutstandingLeases) {
    SnapshotExchange pages(1);
    World world(1, {1, 1, 3, 1});
    world.create({1, {{Ball{.5f}}}, {{1.e7, 1, 2}}});
    ASSERT_EQ(pages.publish(world.snapshot()), SnapshotPublish::published);
    std::latch acquired(1), closing(1);
    std::atomic<bool> finished{};
    std::jthread render([&] {
        auto lease = std::get<Lease>(pages.acquire());
        acquired.count_down();
        closing.wait();
        EXPECT_EQ(std::get<SnapshotUnavailable>(pages.acquire()), SnapshotUnavailable::stopped);
        EXPECT_EQ(lease.snapshot().bodies.front().current.center.y, 1.);
        finished.store(true, std::memory_order_relaxed);
    });
    acquired.wait();
    pages.stop();
    EXPECT_EQ(pages.publish(world.snapshot()), SnapshotPublish::stopped);
    closing.count_down();
    pages.drain();
    EXPECT_TRUE(finished.load(std::memory_order_relaxed));
}

TEST(PhysicsIslands, DrainRenderAndWorkersBeforeReclaimingStaticScene) {
    omg::CountingResource memory;
    std::weak_ptr<const CookedChunk> weak;
    {
        const ChunkKey key{1, 1000};
        StaticTable table(Grid{glm::dvec3(-16), 32, {1, 1, 1}}, 1);
        PagePair commands(1);
        {
            const WorldTriangle floor[] = {
                {{-16, -16, 0}, {16, -16, 0}, {16, 16, 0}, 1},
                {{-16, -16, 0}, {16, 16, 0}, {-16, 16, 0}, 2},
            };
            const auto chunk = cook(key, 1, {}, floor);
            weak = chunk;
            const Command add = Mount{{0, 1}, chunk};
            ASSERT_EQ(seal(commands, {1, 1, {&add, 1}}), Publish::accepted);
            ASSERT_EQ(commit(table, commands, 1), Commit::applied);
        }

        World world(128, {256, 256, 768, 0}, {}, memory);
        world.execution({4, true, true, 8});
        SnapshotExchange pages(128, memory);
        for (unsigned i = 0; i < 128; ++i) {
            glm::dvec3 position{double(i % 16) - 7.5, double(i / 16) - 3.5, .25};
            world.create({i + 1, {{Ball{.25f}}}, {position}});
        }
        const auto result = world.step(Gravity(glm::vec3(0, 0, -9.81f)), table.view());
        ASSERT_EQ(result.status, Status::advanced);
        ASSERT_EQ(result.staticPoints, 128u);
        ASSERT_EQ(pages.publish(world.snapshot()), SnapshotPublish::published);
        std::latch closing(1);
        std::jthread render([&, lease = std::get<Lease>(pages.acquire())] {
            auto view = table.view();
            closing.wait();
            EXPECT_EQ(lease.snapshot().bodies.size(), 128u);
            EXPECT_EQ(view.epoch(), 1u);
        });
        pages.stop();
        closing.count_down();
        render.join();
        pages.drain();
        const Command remove = Unmount{{0, 1}, key};
        ASSERT_EQ(seal(commands, {2, 2, {&remove, 1}}), Publish::accepted);
        ASSERT_EQ(commit(table, commands, 2), Commit::applied);
        EXPECT_FALSE(weak.expired());
        EXPECT_EQ(table.reclaim(), 1u);
        EXPECT_TRUE(weak.expired());
    }
    EXPECT_EQ(memory.liveBytes(), 0u);
}
} // namespace
