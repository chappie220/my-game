#include "engine/core/event_queue.hpp"
#include "engine/core/frame_clock.hpp"
#include "engine/memory/counting_resource.hpp"
#include "engine/scene/scene.hpp"
#include "engine/threading/task_system.hpp"
#include "engine/world/coordinates.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <memory_resource>
#include <thread>

namespace {
using namespace omg;

TEST(FrameClock, CarriesFractionAndCapsCatchUp) {
    FrameClock clock(0.125, 4);
    EXPECT_EQ(clock.advance(0.0625).fixedSteps, 0u);
    const auto next = clock.advance(0.25);
    EXPECT_EQ(next.fixedSteps, 2u);
    EXPECT_DOUBLE_EQ(next.alpha, 0.5);
    const auto stall = clock.advance(16);
    EXPECT_DOUBLE_EQ(stall.elapsed, 16);
    EXPECT_EQ(stall.fixedSteps, 4u);
    EXPECT_DOUBLE_EQ(stall.alpha, 0.5);
    EXPECT_THROW(clock.advance(-1), std::invalid_argument);
    EXPECT_THROW(FrameClock(0), std::invalid_argument);
}

TEST(EventQueue, HandlerEventsWaitForNextBatch) {
    EventQueue<int> queue;
    queue.push(1);
    queue.push(2);
    for (auto value : queue.drain())
        queue.push(value * 10);
    EXPECT_EQ(queue.drain(), (std::vector<int>{10, 20}));
    EXPECT_TRUE(queue.drain().empty());
}

TEST(ResourceStore, RejectsForeignAndStaleHandles) {
    ResourceStore<std::string> store, other;
    const auto initial = store.emplace("original");
    const auto foreign = other.emplace("another");
    auto *stable = store.get(initial);
    for (int i = 0; i < 4096; ++i)
        store.emplace("extra");
    EXPECT_EQ(stable, store.get(initial));
    EXPECT_FALSE(store.erase(foreign));
    ASSERT_TRUE(store.erase(initial));
    EXPECT_FALSE(store.erase(initial));
    const auto replacement = store.emplace("replacement");
    EXPECT_EQ(initial.slot, replacement.slot);
    EXPECT_NE(initial.generation, replacement.generation);
    EXPECT_EQ(store.get(initial), nullptr);
    EXPECT_EQ(*store.get(replacement), "replacement");
}

TEST(Scene, FixedMotionSpatialQueryAndDestruction) {
    FrameClock clock(0.25);
    Scene scene;
    const auto moving = scene.create({{1e10, 0, 0}});
    scene.create();
    scene.entities().add<Velocity>(moving, glm::dvec3(2, 0, 0));
    const auto tick = clock.advance(1.125);
    for (unsigned i = 0; i < tick.fixedSteps; ++i)
        scene.step(tick.fixedDelta);
    const auto transform = scene.transform(moving);
    EXPECT_DOUBLE_EQ(transform.position.x, 1e10 + 2);
    EXPECT_FLOAT_EQ(transform.matrix({1e10, 0, 0})[3].x, 2);
    EXPECT_EQ(scene.within({1e10, 0, 0}, 2), std::vector<Entity>{moving});
    EXPECT_TRUE(scene.entities().remove<Velocity>(moving));
    EXPECT_FALSE(scene.entities().remove<Velocity>(moving));
    scene.step(tick.fixedDelta);
    EXPECT_DOUBLE_EQ(scene.transform(moving).position.x, transform.position.x);
    EXPECT_TRUE(scene.entities().destroy(moving));
    EXPECT_THROW(scene.transform(moving), std::out_of_range);
    EXPECT_TRUE(scene.within({1e10, 0, 0}, 2).empty());
}

TEST(Scene, CameraProjectsRelativeCoordinatesIntoVulkanClipSpace) {
    Scene scene;
    const glm::dvec3 origin(1e12, 0, 0);
    const auto camera = scene.createCamera(origin + glm::dvec3(0, 0, 5), origin);
    const auto vp = scene.cameraViewProjection(camera, 1, origin);
    const auto center = vp * glm::vec4(0, 0, 0, 1);
    const auto above = vp * glm::vec4(0, 1, 0, 1);
    EXPECT_NEAR(center.x / center.w, 0, 1e-6f);
    EXPECT_NEAR(center.y / center.w, 0, 1e-6f);
    EXPECT_LT(above.y / above.w, 0);
    EXPECT_GT(center.z / center.w, 0);
    EXPECT_LT(center.z / center.w, 1);
    EXPECT_THROW(scene.cameraViewProjection(camera, 0), std::invalid_argument);
    EXPECT_THROW(scene.createCamera(origin, origin), std::invalid_argument);
}

TEST(World, RegionBoundaryAndNegativeCoordinates) {
    const auto address = splitPosition({-1, -2048, 2048.125}, 1024);
    EXPECT_EQ(address.region.x, -1);
    EXPECT_EQ(address.region.y, -2);
    EXPECT_EQ(address.region.z, 2);
    EXPECT_DOUBLE_EQ(address.offset.x, 1023);
    EXPECT_DOUBLE_EQ(address.offset.y, 0);
    EXPECT_DOUBLE_EQ(address.offset.z, 0.125);
    const auto decimal = splitPosition({1, 0, 0}, 0.1);
    EXPECT_EQ(decimal.region.x, 9);  // 10 * the binary64 value of 0.1 exceeds 1.
    EXPECT_LT(decimal.offset.x, 0.1);
    EXPECT_GT(decimal.offset.x, 0.09);
    EXPECT_THROW(splitPosition({}, 0), std::invalid_argument);
    EXPECT_THROW(splitPosition({0x1p63, 0, 0}, 1), std::out_of_range);
}

TEST(Memory, ScopeReleasesAlignedAllocation) {
    CountingResource counted;
    {
        struct alignas(128) Entry {
            int id;
        };
        std::pmr::vector<Entry> entries(&counted);
        entries.resize(3);
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(entries.data()) % 128, 0u);
        EXPECT_GE(counted.liveBytes(), 3 * sizeof(Entry));
    }
    EXPECT_EQ(counted.liveBytes(), 0u);
    EXPECT_GE(counted.peakBytes(), 384u);
    EXPECT_EQ(counted.allocations(), 1u);
}

TEST(Tasks, DependencyFailurePropagatesAndShutdownDrains) {
    std::atomic_int count{};
    {
        TaskSystem pool(2);
        auto first = pool.submit([&] { ++count; });
        auto second = pool.submitAfter(first, [&] { ++count; });
        auto error = pool.submitAfter(second, [] { throw std::runtime_error("failure"); });
        auto skipped = pool.submitAfter(error, [&] { count += 1000; });
        EXPECT_THROW(skipped.get(), std::runtime_error);
        for (int i = 0; i < 100; ++i)
            pool.submit([&] { ++count; });
        TaskSystem other(1);
        EXPECT_THROW(other.submitAfter(first, [] {}), std::invalid_argument);
    }
    EXPECT_EQ(count.load(), 102);
}

TEST(Tasks, BlockedDependencyLeavesWorkersAvailable) {
    TaskSystem pool(2);
    std::promise<void> unblock;
    const auto gate = unblock.get_future().share();
    auto waiting = pool.submit([gate] { gate.wait(); });
    std::atomic_bool completed{};
    auto dependent = pool.submitAfter(waiting, [&] { completed = true; });
    pool.submit([&] { unblock.set_value(); });
    dependent.get();
    EXPECT_TRUE(completed.load());
}
} // namespace
