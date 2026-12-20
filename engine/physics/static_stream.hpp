#pragma once
#include "engine/physics/static_chunk.hpp"
#include <atomic>

namespace omg::physics::rigid {
struct Slot {
    std::uint32_t index;
    std::uint64_t generation; // starts at one; each completed unmount increments it
};
struct Mount {
    Slot slot;
    std::shared_ptr<const CookedChunk> chunk;
};
struct Unmount {
    Slot slot;
    ChunkKey key;
};
using Command = std::variant<Mount, Unmount>;
struct Batch {
    std::uint64_t epoch, applyTick;
    std::span<const Command> commands;
};
enum class Publish { accepted, busy, superseded, insufficientCapacity };
enum class Commit {
    applied,
    empty,
    deferred,
    readersActive,
    retirementFull,
    insufficientCapacity,
    superseded
};

class StaticTable;
class PagePair {
  public:
    explicit PagePair(std::size_t maxCommands);
    ~PagePair();
    PagePair(const PagePair &) = delete;
    PagePair &operator=(const PagePair &) = delete;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    friend Publish seal(PagePair &, Batch);
    friend Commit commit(StaticTable &, PagePair &, std::uint64_t);
};
// One resource producer, one simulation consumer. Retry a stalled commit with
// the same pages. A superseded batch is consumed without changing the table.
[[nodiscard]] Publish seal(PagePair &, Batch);
[[nodiscard]] Commit commit(StaticTable &, PagePair &, std::uint64_t tick);

struct Grid {
    glm::dvec3 origin; // minimum corner, slot = x + nx * (y + ny * z)
    double width;
    glm::uvec3 counts;
};
struct PlanetCover {
    glm::dvec3 center;
    std::span<const ChunkKey> catalog; // copied; index is the slot number
};
struct Miss {};
// Unseen grid cells use face=UINT32_MAX, signed x/y and signed z in level.
struct Pending {
    ChunkKey required;
};
using RayResult = std::variant<Hit, Miss, Pending>;

// Hit.distance measures centre travel. Hit.point lies on the triangle.
struct WorldSphereSweep {
    glm::dvec3 origin, direction;
    double maxDistance, radius;
    WorldSphereSweep(glm::dvec3 p, glm::dvec3 dir, double length, double r)
        : origin(p), direction(dir), maxDistance(length), radius(r) {}
};

class StaticView {
  public:
    StaticView(const StaticView &) = delete;
    StaticView &operator=(const StaticView &) = delete;
    ~StaticView();
    std::uint64_t epoch() const;
    std::uint64_t scene() const;
    bool unchanged(const Sweep &, std::uint64_t since) const;
    Coverage coverage(const Sweep &) const;
    using Visitor = void (*)(void *, const CookedChunk &, const WorldTriangle &);
    void visit(glm::dvec3 lo, glm::dvec3 hi, void *context, Visitor callback) const;

  private:
    explicit StaticView(const StaticTable &);
    const StaticTable &owner_;
    friend class StaticTable;
    friend RayResult cast(const StaticView &, const WorldRay &);
    friend RayResult cast(const StaticView &, const WorldSphereSweep &);
};
[[nodiscard]] RayResult cast(const StaticView &, const WorldRay &);
[[nodiscard]] RayResult cast(const StaticView &, const WorldSphereSweep &);

// The table owns the mounted chunks and outlives all views and the recycler.
// Drain workers and release their views before the owner commits between ticks.
// A racing external lease delays commit. Stop admitting requests, join readers
// and the recycler, then destroy the table. No lease may outlive its table.
class StaticTable {
  public:
    StaticTable(Grid, std::size_t retireCapacity);
    StaticTable(PlanetCover, std::size_t retireCapacity);
    // Supplemental slots follow the cone catalog. They may straddle faces and
    // overlap the terrain, but can never satisfy missing terrain coverage.
    StaticTable(PlanetCover, std::size_t retireCapacity, std::size_t supplementalSlots);
    ~StaticTable();
    StaticTable(const StaticTable &) = delete;
    StaticTable &operator=(const StaticTable &) = delete;
    StaticView view() const { return StaticView(*this); }
    std::size_t reclaim(); // only on the resource thread
  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    friend class StaticView;
    friend Commit commit(StaticTable &, PagePair &, std::uint64_t);
    friend RayResult cast(const StaticView &, const WorldRay &);
    friend RayResult cast(const StaticView &, const WorldSphereSweep &);
};
} // namespace omg::physics::rigid
