#include "game/runtime/planet_collision.hpp"
#include "engine/physics/terrain_cook.hpp"

#include <algorithm>
#include <bit>
#include <set>
#include <stdexcept>

namespace omg::planet {
namespace {
namespace r = physics::rigid;
using Chunk = std::shared_ptr<const r::CookedChunk>;
using Chunks = std::map<Patch, Chunk>;
constexpr unsigned nearLevel = 17;
constexpr unsigned surfaceLevel = 19;

r::ChunkKey key(std::uint64_t world, Patch p) {
    const auto [face, level, x, y] = p.tile;
    // Six faces, five level bits, two 24-bit coordinates and a four-bit seam.
    const auto id = (std::uint64_t(face + 1) << 57) | (std::uint64_t(level) << 52) |
                    (std::uint64_t(x) << 28) | (std::uint64_t(y) << 4) | p.stitch;
    return {world, id, face, level, x, y, p.stitch};
}

// A PlanetCover has a fixed slot directory. Reserve the next ring of local
// LOD transitions, without cooking or mounting anything not in active().
std::set<Patch> directory(const Chunks &active) {
    std::set<Tile> roots;
    std::set<Patch> slots;
    if (active.empty()) {
        for (unsigned face = 0; face < 6; ++face)
            slots.insert(Patch{{face, 0, 0, 0}, 0});
        return slots;
    }
    for (const auto &[patch, chunk] : active) {
        slots.insert(patch);
        const auto &t = patch.tile;
        const unsigned shift = t.level - nearLevel;
        const Tile root{t.face, nearLevel, t.x >> shift, t.y >> shift};
        roots.insert(root);
        for (const auto edge : {Left, Right, Bottom, Top})
            roots.insert(neighbor(root, edge));
    }
    for (const auto root : roots) {
        for (unsigned level = nearLevel; level <= surfaceLevel; ++level) {
            const auto n = 1u << (level - nearLevel);
            for (unsigned i = 0; i < n * n; ++i) {
                const Tile t{root.face, level, root.x * n + i % n, root.y * n + i / n};
                // Only edges on the outside of a sibling group can be coarse.
                const unsigned x = (t.x & 1) ? Right : Left;
                const unsigned y = (t.y & 1) ? Top : Bottom;
                for (unsigned mask : {0u, x, y, x | y})
                    slots.insert({t, mask});
            }
        }
    }
    return slots;
}

struct Region {
    std::map<Patch, r::Slot> slots;
    std::unique_ptr<r::StaticTable> table;
    r::PagePair pages;
    Chunks mounted;

    std::vector<Chunk> roads;
    std::vector<r::Slot> roadSlots;

    Region(std::uint64_t world, const std::set<Patch> &patches, std::size_t count = 0)
        : pages((patches.size() + count) * 2), roadSlots(count) {
        std::vector<r::ChunkKey> catalog;
        catalog.reserve(patches.size());
        for (const auto &p : patches) {
            slots.emplace(p, r::Slot{std::uint32_t(catalog.size()), 1});
            catalog.push_back(key(world, p));
        }
        for (std::size_t i = 0; i < count; ++i)
            roadSlots[i] = {std::uint32_t(catalog.size() + i), 1};
        table = std::make_unique<r::StaticTable>(r::PlanetCover{{}, catalog}, catalog.size() + count, count);
    }

    void replace(Chunks next, std::span<const Chunk> layers, std::uint64_t epoch) {
        // Stable traversal order even when worker completions arrive out of order.
        std::vector<Chunk> incoming(layers.begin(), layers.end());
        const auto object = [](const Chunk &c) { return c->key.object; };
        std::ranges::sort(incoming, {}, object);
        if (std::ranges::adjacent_find(incoming, {}, object) != incoming.end())
            throw std::logic_error("duplicate highway collision object");
        std::vector<r::Command> batch;
        for (const auto &[p, chunk] : mounted) {
            const auto it = next.find(p);
            if (it == next.end() || it->second != chunk)
                batch.emplace_back(r::Unmount{slots.at(p), chunk->key});
        }
        const auto removals = batch.size();
        for (const auto &[p, chunk] : next) {
            const auto it = mounted.find(p);
            if (it != mounted.end() && it->second == chunk)
                continue;
            auto slot = slots.at(p);
            if (it != mounted.end())
                ++slot.generation;
            batch.emplace_back(r::Mount{slot, chunk});
        }
        auto nextSlots = roadSlots;
        for (std::size_t i = 0; i < std::max(roads.size(), incoming.size()); ++i) {
            if (i < roads.size()) {
                if (i < incoming.size() && roads[i] == incoming[i])
                    continue;
                batch.emplace_back(r::Unmount{nextSlots[i], roads[i]->key});
                ++nextSlots[i].generation;
            }
            if (i < incoming.size())
                batch.emplace_back(r::Mount{nextSlots[i], incoming[i]});
        }
        if (batch.empty())
            return;
        if (r::seal(pages, {epoch, epoch, batch}) != r::Publish::accepted ||
            r::commit(*table, pages, epoch) != r::Commit::applied)
            throw std::logic_error("invalid planetary collision cover transaction");
        for (std::size_t i = 0; i < removals; ++i) {
            const auto &k = std::get<r::Unmount>(batch[i]).key;
            ++slots.at({{k.face, k.level, k.x, k.y}, k.stitch}).generation;
        }
        mounted = std::move(next);
        roads = std::move(incoming);
        roadSlots = std::move(nextSlots);
        table->reclaim();
    }
};
} // namespace

struct PlanetCollision::Impl {
    explicit Impl(const Definition &def)
        : world(def.id), definition(def.key()), effort(def.effort), region(std::make_unique<Region>(world, directory({}))) {}

    const std::uint64_t world;
    const std::string definition;
    const dit::Effort effort;
    const TileStream *owner{};
    std::optional<std::uint64_t> terrainEpoch;
    std::uint64_t publication{};
    std::size_t cooks{};
    std::unique_ptr<Region> region;
    // Only the last two published sets retain cooked resources.
    Chunks previous;
};

PlanetCollision::PlanetCollision(const Definition &def) : impl_(std::make_unique<Impl>(def)) {}
PlanetCollision::~PlanetCollision() = default;
std::size_t PlanetCollision::cooks() const { return impl_->cooks; }
bool PlanetCollision::awaitingRoads() const { return !impl_->terrainEpoch; }
r::StaticView PlanetCollision::view() const { return impl_->region->table->view(); }

void PlanetCollision::sync(const TileStream &stream, RoadCover cover) {
    auto &x = *impl_;
    if (!x.owner) {
        const auto &definition = stream.definition();
        if (definition.key() != x.definition || definition.effort != x.effort)
            throw std::invalid_argument("collision and terrain definitions differ");
        x.owner = &stream;
    } else if (x.owner != &stream) {
        throw std::invalid_argument("planetary collision belongs to another stream");
    }
    if (cover.pending) {
        if (x.terrainEpoch) {
            auto prior = x.region->mounted;
            x.region->replace({}, {}, ++x.publication);
            x.previous = std::move(prior);
            x.terrainEpoch.reset();
        }
        return;
    }
    const auto epoch = stream.stats().epoch;
    if (epoch == x.terrainEpoch && std::ranges::is_permutation(x.region->roads, cover.chunks))
        return;

    Chunks next;
    for (const auto &lease : stream.active()) {
        const auto p = lease->patch;
        // Coarse orbital chords must never become physical ground.
        if (p.tile.level < nearLevel)
            continue;
        auto cached = [&](const Chunks &chunks) -> Chunk {
            auto it = chunks.find(p);
            if (it != chunks.end() && it->second->geometryRevision == lease->checksum)
                return it->second;
            return {};
        };
        auto chunk = cached(x.region->mounted);
        if (!chunk)
            chunk = cached(x.previous);
        if (!chunk) {
            const auto source = r::ActiveTerrain::capture(stream, p).value();
            chunk = source.cookTerrain(x.world, key(x.world, p).object);
            ++x.cooks;
        }
        next.emplace(p, std::move(chunk));
    }

    auto prior = x.region->mounted;
    if (cover.chunks.size() <= x.region->roadSlots.size() &&
        std::ranges::all_of(next, [&](const auto &entry) { return x.region->slots.contains(entry.first); })) {
        x.region->replace(std::move(next), cover.chunks, ++x.publication);
    } else {
        // Build the new index out of sight, then replace it at the frame barrier.
        const auto count = std::max(x.region->roadSlots.size(), std::bit_ceil(cover.chunks.size()));
        auto replacement = std::make_unique<Region>(x.world, directory(next), count);
        replacement->replace(std::move(next), cover.chunks, ++x.publication);
        x.region = std::move(replacement);
    }
    x.previous = std::move(prior);
    x.terrainEpoch = epoch;
}
} // namespace omg::planet
