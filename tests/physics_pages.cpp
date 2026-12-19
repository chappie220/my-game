#include "engine/physics/static_stream.hpp"
#include "engine/threading/task_system.hpp"
#include <array>
#include <future>
#include <gtest/gtest.h>
#include <limits>
#include <semaphore>
#include <thread>

namespace {
using namespace omg::physics::rigid;
using omg::physics::Coverage;
using D = glm::dvec3;
using Lease = std::shared_ptr<const CookedChunk>;
constexpr D anchor{-1.e7, -1.e7, -1.e7};

Lease layer(ChunkKey key, D origin, std::uint64_t revision = 1) {
    const WorldTriangle floor{origin + D(-1, -1, 0), origin + D(1, -1, 0), origin + D(0, 1, 0), 17};
    return cook(key, revision, {origin, glm::dmat3(1)}, {&floor, 1});
}

TEST(PhysicsStreaming, ReadersSeeWholeEpochDuringConcurrentReclamation) {
    StaticTable table(Grid{anchor - D(2), 4, {1, 1, 1}}, 16);
    PagePair pages(1);
    std::atomic<unsigned> reads{}, errors{};
    auto read = [&](std::stop_token stop) {
        while (!stop.stop_requested()) {
            {
                auto view = table.view();
                auto ray = cast(view, {anchor + D(0, 0, 1), {0, 0, -1}, 1.5});
                const auto *hit = std::get_if<Hit>(&ray);
                if (view.epoch() % 2 ? (!hit || hit->object != view.epoch())
                                     : !std::holds_alternative<Pending>(ray))
                    ++errors;
                ++reads;
            }
            std::this_thread::yield();
        }
    };
    std::jthread a(read), b(read), recycle([&](std::stop_token stop) {
        while (!stop.stop_requested()) {
            table.reclaim();
            std::this_thread::yield();
        }
    });
    while (!reads.load())
        std::this_thread::yield();
    for (unsigned epoch = 1; epoch <= 10000; ++epoch) {
        Slot slot{0, (epoch + 1) / 2};
        Command cmd = epoch % 2 ? Command{Mount{slot, layer({1, epoch}, anchor)}}
                                : Command{Unmount{slot, {1, epoch - 1}}};
        ASSERT_EQ(seal(pages, {epoch, epoch, {&cmd, 1}}), Publish::accepted);
        auto status = commit(table, pages, epoch);
        while (status == Commit::readersActive || status == Commit::retirementFull) {
            std::this_thread::yield();
            status = commit(table, pages, epoch);
        }
        ASSERT_EQ(status, Commit::applied);
    }
    a.request_stop();
    b.request_stop();
    a.join();
    b.join();
    EXPECT_EQ(errors.load(), 0u);
}

TEST(PhysicsStreaming, NearestHitRequiresEarlierIntervals) {
    StaticTable table(Grid{anchor - D(2), 4, {1, 1, 3}}, 4);
    PagePair pages(3);
    const auto lower = layer({1, 22}, anchor);
    const auto middle = layer({1, 23}, anchor + D(0, 0, 4));
    const auto top = layer({1, 24}, anchor + D(0, 0, 8));
    const WorldRay ray{anchor + D(0, 0, 7), {0, 0, -3}, 8};
    const std::array<Command, 2> batch{Mount{{0, 1}, lower}, Mount{{2, 1}, top}};
    ASSERT_EQ(seal(pages, {1, 4, batch}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, 3), Commit::deferred);
    ASSERT_EQ(commit(table, pages, 4), Commit::applied);
    {
        const auto view = table.view();
        EXPECT_TRUE(std::holds_alternative<Pending>(cast(view, ray)));
        EXPECT_TRUE(std::holds_alternative<Pending>(cast(view, {anchor + D(0, 0, 7), {0, 0, -1}, 3})));
        EXPECT_TRUE(std::holds_alternative<Miss>(cast(view, {anchor + D(0, 0, 7), {0, 0, -1}, .5})));
        EXPECT_TRUE(std::holds_alternative<Pending>(cast(view, {anchor + D(0, 0, 6), {0, 0, 1}, 2.5})));
        EXPECT_EQ(std::get<Hit>(cast(view, {anchor + D(0, 0, 9), {0, 0, -1}, 9})).object, 24u);
        EXPECT_THROW(
            { [[maybe_unused]] const auto result = cast(view, {anchor, {}, 2}); }, std::invalid_argument);
        EXPECT_THROW(
            { [[maybe_unused]] const auto result = cast(view, {anchor, {1, 0, 0}, -2}); },
            std::invalid_argument);
        EXPECT_THROW(
            {
                [[maybe_unused]] const auto result =
                    cast(view, {anchor, {1, std::numeric_limits<double>::quiet_NaN(), 0}, 2});
            },
            std::invalid_argument);
    }
    const std::array<Command, 1> load{Mount{{1, 1}, middle}};
    ASSERT_EQ(seal(pages, {2, 5, load}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, 5), Commit::applied);
    const auto view = table.view();
    EXPECT_EQ(view.coverage({anchor, anchor + D(0, 0, 8), .125f}), Coverage::ready);
    auto hit = std::get<Hit>(cast(view, ray));
    EXPECT_EQ(hit.object, 23u);
    EXPECT_DOUBLE_EQ(hit.distance, 3.);
    EXPECT_EQ(std::get<Hit>(cast(view, {anchor + D(0, 0, 3), {0, 0, -1}, 4})).object, 22u);
    auto beyond = cast(view, {anchor + D(0, 0, 1), {-1, 0, 0}, 3});
    EXPECT_EQ(std::get<Pending>(beyond).required.x, UINT32_MAX);
    int floors = 0;
    view.visit(anchor - D(0, 0, 1), anchor + D(0, 0, 9), &floors,
               [](void *n, const CookedChunk &, const WorldTriangle &) { ++*static_cast<int *>(n); });
    EXPECT_EQ(floors, 3);
}

TEST(PhysicsStreaming, AtomicRetryAndDeferredReclamation) {
    StaticTable table(Grid{anchor - D(2), 4, {2, 1, 1}}, 1);
    PagePair pages(2);
    const auto second = layer({1, 2}, anchor + D(4, 0, 0));
    const auto firstKey = ChunkKey{1, 1};
    std::weak_ptr<const CookedChunk> old;
    {
        const std::array<Command, 2> load{Mount{{0, 1}, layer(firstKey, anchor)}, Mount{{1, 1}, second}};
        old = std::get<Mount>(load[0]).chunk;
        ASSERT_EQ(seal(pages, {1, 1, load}), Publish::accepted);
    }
    const std::array<Command, 1> remove{Unmount{{0, 1}, firstKey}};
    ASSERT_EQ(seal(pages, {2, 2, remove}), Publish::accepted);
    ASSERT_EQ(seal(pages, {3, 3, remove}), Publish::busy);
    ASSERT_EQ(commit(table, pages, 1), Commit::applied);
    {
        const auto view = table.view();
        EXPECT_EQ(commit(table, pages, 2), Commit::readersActive);
        EXPECT_EQ(view.epoch(), 1u);
    }
    ASSERT_EQ(commit(table, pages, 2), Commit::applied);
    EXPECT_FALSE(old.expired());
    const std::array<Command, 2> change{Mount{{0, 2}, layer(firstKey, anchor, 2)},
                                        Unmount{{1, 1}, second->key}};
    ASSERT_EQ(seal(pages, {3, 3, change}), Publish::accepted);
    EXPECT_EQ(commit(table, pages, 3), Commit::retirementFull);
    EXPECT_EQ(table.view().coverage({anchor, anchor, .25f}), Coverage::pending);
    EXPECT_EQ(table.view().epoch(), 2u);
    ASSERT_EQ(table.reclaim(), 1u);
    EXPECT_TRUE(old.expired());
    EXPECT_EQ(commit(table, pages, 3), Commit::applied);
    EXPECT_EQ(table.view().coverage({anchor, anchor, .25f}), Coverage::ready);
    ASSERT_EQ(seal(pages, {4, 4, remove}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, 4), Commit::superseded);
    EXPECT_EQ(table.view().epoch(), 3u);
    const std::array<Command, 3> extra{remove[0], change[0], change[1]};
    EXPECT_EQ(seal(pages, {5, 5, extra}), Publish::insufficientCapacity);
    EXPECT_EQ(commit(table, pages, 5), Commit::empty);
    const std::array<Command, 1> bad{Unmount{{2, 2}, firstKey}};
    ASSERT_EQ(seal(pages, {5, 5, bad}), Publish::accepted);
    EXPECT_THROW({ [[maybe_unused]] const auto result = commit(table, pages, 5); }, std::out_of_range);
    ASSERT_EQ(table.view().epoch(), 3u);
}

TEST(PhysicsStreaming, NoPartialPlanetLodOrDoubleCoverage) {
    std::array<ChunkKey, 6> keys{{{1, 1, 0, 0, 0, 0, 0}, {1, 2, 4, 0, 0, 0, 0}}};
    for (unsigned j = 0; j < 4; ++j)
        keys[j + 2] = {1, j + 3, 4, 1, j % 2, j / 2, 1};
    StaticTable table(PlanetCover{anchor - D(10, 0, 10), keys}, 8);
    PagePair pages(8);
    const std::array<Command, 2> load{Mount{{0, 1}, layer(keys[0], anchor)},
                                      Mount{{1, 1}, layer(keys[1], anchor)}};
    ASSERT_EQ(seal(pages, {1, 1, load}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, 1), Commit::applied);
    EXPECT_EQ(table.view().coverage({anchor, anchor, .125f}), Coverage::ready);
    std::array<Command, 5> refine{Unmount{{1, 1}, keys[1]}};
    for (unsigned i = 2; i < 6; ++i)
        refine[i - 1] = Mount{{i, 1}, layer(keys[i], anchor)};
    ASSERT_EQ(seal(pages, {2, 2, std::span(refine).first(4)}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, 2), Commit::superseded);
    EXPECT_EQ(table.view().epoch(), 1u);
    ASSERT_EQ(seal(pages, {3, 3, refine}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, 3), Commit::applied);
    EXPECT_EQ(table.view().coverage({anchor - D(.5, 0, 0), anchor + D(.5, 0, 0), .125f}), Coverage::ready);
    const auto seam = cast(table.view(), {anchor + D(0, 0, 1), {0, 0, -1}, 2});
    ASSERT_TRUE(std::holds_alternative<Hit>(seam));
    EXPECT_EQ(std::get<Hit>(seam).object, 1u);
    const std::array<Command, 1> withdraw{Unmount{{0, 1}, keys[0]}};
    ASSERT_EQ(seal(pages, {4, 4, withdraw}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, 4), Commit::applied);
    EXPECT_EQ(table.view().coverage({anchor, anchor, .125f}), Coverage::pending);
    EXPECT_TRUE(std::holds_alternative<Pending>(cast(table.view(), {anchor + D(0, 0, 1), {0, 0, -1}, 2})));
}

TEST(PhysicsStreaming, AsyncReplayAcrossTenThousandReplacements) {
    constexpr unsigned rounds = 10000;
    const std::array keys{ChunkKey{1, 1, 4, 1, 1, 1, 2}, ChunkKey{1, 2, 0, 0, 0, 0, 0}};
    const PlanetCover cover{anchor - D(1.e6, 1.e5, 1.e6), keys};
    StaticTable live(cover, 4), reference(cover, 4);
    PagePair queue(4), replay(4);
    // On the +Z / +X boundary a point with local height z is at x=z.
    const auto delta = D(4, 0, 4);
    const auto seam = anchor;
    auto decks = [&](unsigned side) {
        std::vector<WorldTriangle> source;
        for (const auto &p : {anchor, anchor + delta}) {
            const D u(side ? 2. : -2., 0, 0), v(0, 2, 0), a = p - v * .5;
            source.push_back({a, a + u, a + u + v, source.size() + 1});
            source.push_back({a, a + u + v, a + v, source.size() + 1});
        }
        return cook(keys[side], 1, {anchor, glm::dmat3(1)}, source);
    };
    const auto left = decks(0), right = decks(1);
    const Gravity gravity(glm::vec3(0, 0, -9.81f));
    World flight(2, {8, 16, 48, 4}), control(2, {8, 16, 48, 4});
    for (auto *world : {&flight, &control}) {
        world->create({101, {{Ball{.25f}}}, {anchor + D(0, 0, .25)}});
        world->create({102, {{Ball{.25f}}}, {anchor + delta + D(0, 0, .25)}});
    }
    std::uint64_t digest = 0, expected = 0;
    auto record = [&](World &world, const StaticView &view, std::uint64_t &hash) {
        EXPECT_EQ(view.coverage({seam, seam, .1f}), Coverage::ready);
        const auto result = world.step(gravity, view);
        ASSERT_EQ(result.status, Status::advanced);
        ASSERT_EQ(result.staticPoints, 2u);
        for (const auto &contact : world.contacts())
            hash = hash * 0x100000001b3ULL ^ (contact.a + contact.b * 137 + contact.feature);
        for (auto p : {anchor, anchor + delta}) {
            const auto hit = std::get<Hit>(cast(view, {p + D(0, 0, 1), {0, 0, -1}, 2}));
            hash = (hash * 0x100000001b3ULL) ^ ((hit.object << 32) + hit.feature + view.epoch());
        }
    };

    // The first worker is gated until a newer task has completed. Queued
    // cancellation is deterministic: with both workers held no job can start.
    omg::TaskSystem pool(2);
    std::array<Command, 2> commands;
    std::counting_semaphore<2> resume(0);
    std::binary_semaphore completed(0);
    std::atomic<unsigned> cancelledRuns{};
    for (std::uint64_t i = 1; i <= rounds; ++i) {
        const auto tick = i * 2;
        std::array<Command, 2> obsolete;
        auto late = pool.submit([&] {
            resume.acquire();
            obsolete = {Mount{{0, i}, left}, Mount{{1, i}, right}};
        });
        auto newer = pool.submit([&] {
            commands = {Mount{{0, i}, left}, Mount{{1, i}, right}};
            if (i % 2)
                std::swap(commands[0], commands[1]);
            completed.release();
            resume.acquire();
        });
        completed.acquire();
        auto cancelled = pool.submit([&] { ++cancelledRuns; });
        const bool removed = pool.cancel(cancelled);
        const auto accepted = seal(queue, {tick, tick, commands});
        resume.release(2);
        newer.get();
        late.get();
        ASSERT_TRUE(removed);
        ASSERT_EQ(accepted, Publish::accepted);
        ASSERT_EQ(seal(queue, {tick - 1, tick - 1, obsolete}), Publish::superseded);
        ASSERT_EQ(seal(replay, {tick, tick, obsolete}), Publish::accepted);
        ASSERT_EQ(commit(live, queue, tick), Commit::applied);
        ASSERT_EQ(commit(reference, replay, tick), Commit::applied);
        record(flight, live.view(), digest);
        record(control, reference.view(), expected);

        const std::array<Command, 2> withdraw{Unmount{{0, i}, left->key}, Unmount{{1, i}, right->key}};
        auto publish = pool.submit([&] {
            if (seal(queue, {tick + 1, tick + 1, withdraw}) != Publish::accepted)
                throw std::runtime_error("unexpected full page");
        });
        Commit outcome;
        do {
            outcome = commit(live, queue, tick + 1);
            if (outcome == Commit::empty)
                std::this_thread::yield();
        } while (outcome == Commit::empty && publish.state() != omg::TaskState::failed);
        publish.get();
        ASSERT_EQ(outcome, Commit::applied);
        ASSERT_EQ(seal(replay, {tick + 1, tick + 1, withdraw}), Publish::accepted);
        ASSERT_EQ(commit(reference, replay, tick + 1), Commit::applied);
        ASSERT_EQ(live.view().coverage({seam, seam, .1f}), Coverage::pending);
        const auto lo = flight.snapshot().bodies[0].current.center;
        const auto hi = flight.snapshot().bodies[1].current.center;
        ASSERT_EQ(flight.step(gravity, live.view()).status, Status::waitingForCoverage);
        ASSERT_EQ(control.step(gravity, reference.view()).status, Status::waitingForCoverage);
        ASSERT_EQ(flight.snapshot().bodies[0].current.center, lo);
        ASSERT_EQ(flight.snapshot().bodies[1].current.center, hi);
        ASSERT_EQ(digest, expected);
        ASSERT_EQ(live.reclaim(), 2u);
        ASSERT_EQ(reference.reclaim(), 2u);
    }
    auto failed = pool.submit([] { throw std::runtime_error("cooking failure"); });
    EXPECT_THROW(failed.get(), std::runtime_error);
    pool.shutdown();
    EXPECT_EQ(cancelledRuns.load(), 0u);
    EXPECT_EQ(digest, expected);
    RecordProperty("replay_digest", std::to_string(digest));
    RecordProperty("rounds", rounds);
}
} // namespace
