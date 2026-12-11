#include "engine/streaming/tiles.hpp"
#include <atomic>
#include <future>
#include <gtest/gtest.h>
#include <thread>

namespace {
using namespace omg;
using namespace omg::planet;
constexpr Request a{{{0, 1, 0, 0}, 0}, 1, 1}, b{{{0, 1, 1, 0}, 0}, 10, 1},
    c{{{0, 1, 1, 1}, 0}, 2, 1};

Terrain fixture(const Definition &, Patch key) {
  Terrain out{};
  out.patch = key;
  out.mesh.vertices.resize(4);
  out.collision.resize(4);
  out.generationMs = 1;
  return out;
}

template <class Requests>
bool pump(TileStream &stream, const Requests &requests) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  do {
    stream.update(requests);
    stream.submitted();
    if (stream.settled())
      return true;
    std::this_thread::yield();
  } while (std::chrono::steady_clock::now() < end);
  return false;
}

TEST(PlanetStreaming, PriorityDuplicatesBudgetAndSubmissionGate) {
  TaskSystem tasks(1);
  ResourceManager catalog(tasks);
  TileStream stream(catalog, {}, 1, 1, 3, fixture);
  const std::array requests{a, b, a};
  stream.update(requests);
  EXPECT_EQ(stream.stats().generating, 1u);
  EXPECT_STREQ(stream.state(a.patch), "Requested");
  EXPECT_STREQ(stream.state(b.patch), "Generating");
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(3);
  while (stream.stats().generated < 2 &&
         std::chrono::steady_clock::now() < deadline)
    stream.update(requests);
  ASSERT_EQ(stream.uploads().size(), 1u);
  EXPECT_EQ(stream.uploads().front()->patch, b.patch);
  EXPECT_FALSE(stream.submitted());
  EXPECT_FALSE(stream.submitted());
  EXPECT_TRUE(stream.active().empty());
  stream.update(requests);
  EXPECT_EQ(stream.uploads().size(), 2u);
  EXPECT_TRUE(stream.submitted());
  EXPECT_EQ(stream.stats().generated, 2u);
  EXPECT_EQ(stream.stats().generationMs, 2.);
  EXPECT_EQ(stream.active().size(), 2u);
  EXPECT_TRUE(stream.settled());
  EXPECT_TRUE(stream.uploads().empty());
}

TEST(PlanetStreaming, RetainsOldCoverAcrossBudgetFailureEvictionAndReload) {
  TaskSystem tasks(2);
  ResourceManager catalog(tasks);
  TileStream stream(catalog, {}, 1, 1, 2, fixture);
  ASSERT_TRUE(pump(stream, std::array{a}));
  auto pinned = stream.active().front();
  EXPECT_THROW(stream.update(std::array{b, c}), std::length_error);
  EXPECT_EQ(stream.active().front(), pinned);
  stream.update(std::array{b});
  EXPECT_STREQ(stream.state(a.patch), "Evicting");
  ASSERT_TRUE(pump(stream, std::array{b}));
  ASSERT_TRUE(pump(stream, std::array{a}));
  EXPECT_EQ(stream.active().front(), pinned);
  EXPECT_EQ(stream.stats().hits, 1u);
  ASSERT_TRUE(pump(stream, std::array{c}));
  EXPECT_EQ(stream.stats().cached, 2u);
  EXPECT_EQ(stream.stats().evicted, 1u);
  ASSERT_TRUE(pump(stream, std::array{b}));
  EXPECT_STREQ(stream.state(a.patch), "Unloaded");
  EXPECT_EQ(pinned->patch, a.patch);
  EXPECT_EQ(pinned->collision.size(), 4u);
  EXPECT_TRUE(pump(stream, std::array<Request, 0>{}));
  EXPECT_TRUE(stream.active().empty());
}

TEST(PlanetStreaming, ReturnBeforeUploadKeepsFooting) {
  TaskSystem tasks(1);
  ResourceManager catalog(tasks);
  TileStream stream(catalog, {}, 1, 1, 2, fixture);
  ASSERT_TRUE(pump(stream, std::array{a}));
  const auto pinned = stream.active().front();
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  do {
    stream.update(std::array{b});
  } while (stream.uploads().empty() && std::chrono::steady_clock::now() < end);
  ASSERT_FALSE(stream.uploads().empty());
  stream.update(std::array{a});
  EXPECT_TRUE(stream.uploads().empty());
  ASSERT_TRUE(stream.submitted());
  EXPECT_TRUE(stream.settled());
  EXPECT_EQ(stream.active().front(), pinned);
}

TEST(PlanetStreaming, LateWorkerCannotOverwriteRecycledHandle) {
  TaskSystem tasks(2);
  ResourceManager catalog(tasks);
  std::promise<void> started, release;
  auto gate = release.get_future().share();
  std::atomic<unsigned> calls{};
  TileStream stream(catalog, {}, 1, 1, 4, [&](const Definition &d, Patch key) {
    auto value = fixture(d, key);
    value.checksum = ++calls;
    if (value.checksum == 1) {
      started.set_value();
      gate.wait_for(std::chrono::seconds(4));
    }
    return value;
  });
  stream.update(std::array{a});
  started.get_future().get();
  stream.update(std::array{b}, true);
  stream.update(std::array{a}, true);
  const auto ready = pump(stream, std::array{a});
  release.set_value();
  tasks.shutdown();
  ASSERT_TRUE(ready);
  ASSERT_EQ(stream.active().size(), 1u);
  EXPECT_NE(stream.active().front()->checksum, 1u);
  EXPECT_EQ(stream.stats().cancelled, 2u);
  EXPECT_THROW(stream.update(std::array{c}), std::logic_error);
  EXPECT_EQ(stream.active().front()->patch, a.patch);
}

TEST(PlanetStreaming, ChangingTargetsProgressAndTransientErrorsRetry) {
  TaskSystem tasks(1);
  ResourceManager catalog(tasks);
  std::atomic<unsigned> calls{};
  TileStream stream(catalog, {}, 1, 1, 3, [&](const Definition &d, Patch key) {
    if (++calls == 1)
      throw std::runtime_error("transient generation");
    return fixture(d, key);
  });
  stream.update(std::array{a});
  ASSERT_TRUE(pump(stream, std::array{b}));
  EXPECT_EQ(stream.stats().epoch, 2u);
  EXPECT_EQ(stream.stats().failures, 1u);
  EXPECT_EQ(stream.active().front()->patch, b.patch);
  auto duplicate = b;
  duplicate.patch.stitch = 1;
  EXPECT_THROW(stream.update(std::array{b, duplicate}), std::invalid_argument);
  EXPECT_EQ(stream.active().front()->patch, b.patch);
}

TEST(PlanetStreaming, RepeatedFailurePropagatesWithoutEvictingGround) {
  TaskSystem tasks(1);
  ResourceManager catalog(tasks);
  TileStream stream(catalog, {}, 1, 1, 2, [](const Definition &d, Patch key) {
    if (key == b.patch)
      throw std::domain_error("broken generator");
    return fixture(d, key);
  });
  ASSERT_TRUE(pump(stream, std::array{a}));
  const auto ground = stream.active().front();
  EXPECT_THROW(pump(stream, std::array{b}), std::domain_error);
  EXPECT_EQ(stream.stats().failures, 3u);
  EXPECT_EQ(stream.active().front(), ground);
  stream.update(std::array{a}, true);
  EXPECT_TRUE(stream.submitted());
  EXPECT_TRUE(stream.settled());
  EXPECT_EQ(stream.active().front(), ground);
}

TEST(PlanetStreaming, ExclusiveCancellationProtectsSharedLoad) {
  TaskSystem tasks(1);
  ResourceManager catalog(tasks);
  std::promise<void> release;
  auto gate = release.get_future().share();
  auto block = tasks.submit([gate] { gate.wait_for(std::chrono::seconds(3)); });
  auto h =
      catalog.request<int>(ResourceType::mesh, "terrain", [] { return 1; });
  auto shared =
      catalog.request<int>(ResourceType::mesh, "terrain", [] { return 2; });
  EXPECT_FALSE(catalog.cancelIfExclusive(h));
  EXPECT_TRUE(catalog.release(shared));
  EXPECT_TRUE(catalog.cancelIfExclusive(h));
  EXPECT_THROW(catalog.wait(h), std::runtime_error);
  catalog.release(h);
  release.set_value();
  block.get();
  EXPECT_EQ(catalog.state(h), ResourceState::unloaded);
  EXPECT_FALSE(catalog.cancelIfExclusive(h));
}
} // namespace
