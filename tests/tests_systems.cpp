#include "engine/memory/counting_resource.hpp"
#include "engine/resources/resource_manager.hpp"
#include <gtest/gtest.h>

#include <atomic>
#include <future>

namespace {
using namespace omg;

TEST(TrackedMemory, ReportsIndividualBlocksAndFailedAllocations) {
    CountingResource failed(std::pmr::null_memory_resource());
    EXPECT_THROW((void)failed.allocate(64), std::bad_alloc);
    EXPECT_TRUE(failed.outstanding().empty());
    EXPECT_EQ(failed.allocations(), 0u);
    CountingResource memory;
    auto *block = memory.allocateTracked(128, 256);
    auto records = memory.outstanding();
    ASSERT_EQ(records.size(), 1u);
    EXPECT_EQ(records.front().address, block);
    EXPECT_EQ(records.front().bytes, 128u);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(block) % 256, 0u);
    EXPECT_NE(std::string(records.front().location.file_name()).find("tests_systems.cpp"), std::string::npos);
    memory.deallocate(block, 128, 256);
    EXPECT_TRUE(memory.outstanding().empty());
    EXPECT_EQ(memory.deallocations(), memory.allocations());
}

TEST(Scheduler, CancelPriorityFailureAndFanIn) {
    TaskSystem pool(1);
    std::promise<void> entered, release;
    auto barrier = pool.submit([&] {
        entered.set_value();
        release.get_future().wait();
    });
    entered.get_future().wait();
    EXPECT_EQ(barrier.state(), TaskState::running);
    EXPECT_FALSE(pool.cancel(barrier));
    std::vector<int> order;
    auto low = pool.submit([&] { order.push_back(2); }, TaskPriority::low);
    auto high = pool.submit([&] { order.push_back(1); }, TaskPriority::high);
    auto cancelled = pool.submit([&] { ADD_FAILURE(); });
    auto child = pool.submitAfter(cancelled, [&] { ADD_FAILURE(); });
    EXPECT_TRUE(pool.cancel(cancelled));
    EXPECT_FALSE(pool.cancel(cancelled));
    EXPECT_THROW(cancelled.get(), std::runtime_error);
    std::array dependencies{high, low};
    auto join = pool.submitAfter(dependencies, [&] { order.push_back(3); });
    EXPECT_EQ(join.state(), TaskState::queued);
    release.set_value();
    join.get();
    EXPECT_THROW(child.get(), std::runtime_error);
    EXPECT_EQ(child.state(), TaskState::cancelled);
    EXPECT_EQ(order, (std::vector{1, 2, 3}));
    EXPECT_GT(barrier.executionTime().count(), 0);
    auto failed = pool.submit([] { throw std::range_error("test"); });
    EXPECT_THROW(failed.get(), std::range_error);
    EXPECT_EQ(failed.state(), TaskState::failed);
    EXPECT_NO_THROW(pool.submit([] {}).get());
}

TEST(Scheduler, PreventsWorkerWaitAndRepeatedShutdown) {
    TaskSystem pool(1);
    auto parent = pool.submit([&pool] {
        auto nested = pool.submit([] {});
        EXPECT_THROW(nested.get(), std::logic_error);
        EXPECT_THROW(pool.shutdown(), std::logic_error);
    });
    parent.get();
    std::jthread concurrent([&] { pool.shutdown(); });
    pool.shutdown();
    concurrent.join();
    EXPECT_EQ(parent.state(), TaskState::completed);
    EXPECT_THROW(pool.submit([] {}), std::logic_error);
}

TEST(Scheduler, ConcurrentProducersPublishExactlyOnceAcrossPoolSizes) {
    for (auto workers : {1u, 2u, 4u}) {
        std::array<std::atomic_uint, 2048> counts{};
        TaskSystem pool(workers);
        std::vector<std::jthread> producers;
        for (unsigned batch = 0; batch < 4; ++batch)
            producers.emplace_back([&, batch] {
                for (unsigned i = batch; i < counts.size(); i += 4)
                    pool.submit([&, i] { ++counts[i]; });
            });
        producers.clear();
        pool.shutdown();
        for (const auto &count : counts)
            ASSERT_EQ(count.load(), 1u);
    }
}

TEST(ResourceManager, TracksRequestsAndUnloadsWithoutInvalidatingReaders) {
    TaskSystem pool(1);
    ResourceManager manager(pool);
    std::promise<void> release;
    std::atomic_uint loads{};
    auto first = manager.request<int>(ResourceType::mesh, "cpu", [&] {
        ++loads;
        release.get_future().wait();
        return 42;
    });
    auto duplicate = manager.request<int>(ResourceType::mesh, "cpu", [] { return 0; });
    EXPECT_EQ(first, duplicate);
    EXPECT_EQ(manager.references(first), 2u);
    EXPECT_EQ(manager.state(first), ResourceState::loading);
    EXPECT_FALSE(manager.get(first));
    EXPECT_THROW(manager.request<float>(ResourceType::mesh, "cpu", [] { return 0.f; }),
                 std::invalid_argument);
    release.set_value();
    manager.wait(first);
    EXPECT_EQ(loads.load(), 1u);
    auto reader = manager.get(first);
    ASSERT_TRUE(reader);
    EXPECT_EQ(*reader, 42);
    EXPECT_TRUE(manager.release(first));
    EXPECT_EQ(manager.state(first), ResourceState::ready);
    EXPECT_TRUE(manager.release(duplicate));
    EXPECT_EQ(manager.state(first), ResourceState::unloaded);
    EXPECT_FALSE(manager.release(first));
    auto replacement = manager.request<int>(ResourceType::mesh, "cpu", [] { return 7; });
    EXPECT_NE(replacement, first);
    manager.wait(replacement);
    EXPECT_FALSE(manager.get(first));
    EXPECT_EQ(*reader, 42);
}

TEST(ResourceManager, DropsLateCompletionAndRetriesFailedRequests) {
    TaskSystem pool(2);
    ResourceManager manager(pool);
    std::promise<void> gate, entered;
    auto old = manager.request<int>(ResourceType::audio, "song", [&] {
        entered.set_value();
        gate.get_future().wait();
        return 1;
    });
    entered.get_future().wait();
    EXPECT_TRUE(manager.release(old));
    auto fresh = manager.request<int>(ResourceType::audio, "song", [] { return 2; });
    manager.wait(fresh);
    gate.set_value();
    auto failed =
        manager.request<int>(ResourceType::material, "mat", []() -> int { throw std::range_error("bad"); });
    EXPECT_THROW(manager.wait(failed), std::range_error);
    EXPECT_FALSE(manager.get(failed));
    EXPECT_EQ(manager.state(failed), ResourceState::failed);
    EXPECT_TRUE(manager.release(failed));
    auto retry = manager.request<int>(ResourceType::material, "mat", [] { return 3; });
    manager.wait(retry);
    EXPECT_EQ(*manager.get(retry), 3);
    pool.shutdown();
    EXPECT_EQ(*manager.get(fresh), 2);
    EXPECT_THROW(manager.request<int>(ResourceType::shader, "closed", [] { return 3; }), std::logic_error);
}

TEST(ResourceManager, LoadsFileBytesInEachCategory) {
    TaskSystem workers(2);
    ResourceManager manager(workers);
    // __FILE__ is a real nonempty build input.
    for (auto type : {ResourceType::shader, ResourceType::texture, ResourceType::mesh, ResourceType::material,
                      ResourceType::audio}) {
        auto handle = manager.requestFile(type, __FILE__);
        manager.wait(handle);
        EXPECT_FALSE(manager.get(handle)->empty());
        EXPECT_TRUE(manager.release(handle));
    }
}
} // namespace

TEST(ResourceManager, FileLookupPreservesPathTraversalAndReportsTerminalTransitions) {
    using namespace omg;
    TaskSystem pool(1);
    ResourceManager catalog(pool);
    std::vector<ResourceEvent> seen;
    auto subscription = catalog.events().subscribe(&seen, [&](const auto &update) { seen.push_back(update.event); });
    const std::filesystem::path file = __FILE__;
    auto missing = catalog.requestFile(ResourceType::shader, file.parent_path() / "nonexistent-subdir" / ".." / file.filename());
    auto valid = catalog.requestFile(ResourceType::shader, file);
    EXPECT_NE(missing, valid);
    EXPECT_THROW(catalog.wait(missing), std::runtime_error);
    catalog.wait(valid);
    catalog.dispatchEvents();
    catalog.dispatchEvents();
    catalog.release(valid);
    catalog.dispatchEvents();
    EXPECT_EQ(seen, (std::vector{ResourceEvent::failed, ResourceEvent::loaded, ResourceEvent::unloaded}));
}
TEST(Scheduler, WorkerCanOwnAndDrainIndependentPool) {
    omg::TaskSystem outer(1);
    std::atomic_bool done{};
    outer.submit([&done] {
        omg::TaskSystem inner(1);
        inner.submit([&done] { done = true; });
    }).get();
    EXPECT_TRUE(done);
}
