#include "engine/physics/static_stream.hpp"
#include "engine/planet/types.hpp"
#include "engine/world/coordinates.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace omg::physics::rigid {
namespace {
using D = glm::dvec3;
using Index = std::uint32_t;
using Tick = std::uint64_t;
using Lease = std::shared_ptr<const CookedChunk>;
constexpr Index none = UINT32_MAX;
constexpr Index writing = UINT32_MAX;
enum class Phase { free, writing, sealed, reading };
struct Page {
    std::atomic<Phase> phase{Phase::free};
    Tick epoch, tick;
    std::vector<Command> commands;
};
struct Entry {
    Tick generation{1}, changed{};
    ChunkKey key{};
    Lease chunk;
    Index node = none;
    Tick attempt{};
    Tick stagedGeneration;
    ChunkKey stagedKey;
    bool stagedMount;
};
bool finite(D p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

// Each planetary patch covers a closed cone. Reuse the terrain producer's
// exact cube-face axes and angular projection, including inter-face seams.
struct Cone {
    ChunkKey key;
    std::array<D, 4> inward;
    Index parent;
    Index children = none;
    Index active = none;
    Tick area{}, attempt{}, stagedArea{};
    Index stagedActive;
    Tick full() const { return Tick{1} << (2 * (24 - key.level)); }
    Cone(ChunkKey k, Index p) : key(k), parent(p) {
        const planet::Tile tile{k.face, k.level, k.x, k.y};
        using planet::cells;
        const D corners[]{planet::direction(tile, 0, 0), planet::direction(tile, cells, 0),
                          planet::direction(tile, cells, cells), planet::direction(tile, 0, cells)};
        const D center = planet::direction(tile);
        for (int i = 0; i < 4; ++i) {
            const auto n = glm::normalize(glm::cross(corners[i], corners[(i + 1) % 4] - corners[i]));
            inward[i] = glm::dot(n, center) < 0 ? -n : n;
        }
    }
};
struct Interval {
    double begin, end;
};
bool clip(Interval &range, double offset, double slope) {
    if (slope == 0)
        return offset >= 0;
    const double t = -offset / slope;
    if (slope > 0)
        range.begin = std::max(range.begin, t);
    else
        range.end = std::min(range.end, t);
    return range.begin <= range.end;
}
struct RaySearch {
    WorldRay ray;
    double radius;
    std::optional<Hit> hit;
    std::optional<Pending> missing;
    double firstUnknown = std::numeric_limits<double>::infinity();
    double limit() const { return std::min(firstUnknown, hit ? hit->distance : ray.maxDistance); }
    void pending(double t, ChunkKey key) {
        if (t < firstUnknown || (t == firstUnknown && missing && key < missing->required)) {
            firstUnknown = t;
            missing = Pending{key};
        }
    }
    void test(const Entry &e, Interval segment) {
        if (!e.chunk) {
            pending(segment.begin, e.key);
            return;
        }
        // Keep the same world origin on both sides of a seam. Translating
        // by each entry time separately perturbs equal hits at 10^7 metres.
        const WorldRay path{ray.origin, ray.direction, std::min(limit(), segment.end)};
        const auto h = radius > 0 ? sweepChunk(*e.chunk, path, radius) : raycastChunk(*e.chunk, path);
        if (h && (!hit || h->distance < hit->distance ||
                  (h->distance == hit->distance &&
                   std::pair{h->object, h->feature} < std::pair{hit->object, hit->feature})))
            hit = h;
    }
};
} // namespace

struct PagePair::Impl {
    Page pages[2];
    std::size_t capacity;
    unsigned producer{}, consumer{};
    Tick lastEpoch{}, lastTick{};
    explicit Impl(std::size_t n) : capacity(n) {
        if (!n)
            throw std::invalid_argument("zero static command capacity");
        for (auto &p : pages)
            p.commands.reserve(n);
    }
};
PagePair::PagePair(std::size_t capacity) : impl_(std::make_unique<Impl>(capacity)) {
}
PagePair::~PagePair() = default;

Publish seal(PagePair &pair, Batch batch) {
    auto &x = *pair.impl_;
    if (!batch.epoch || batch.commands.empty())
        throw std::invalid_argument("invalid static batch");
    if (batch.epoch <= x.lastEpoch || batch.applyTick < x.lastTick)
        return Publish::superseded;
    if (batch.commands.size() > x.capacity)
        return Publish::insufficientCapacity;
    auto &page = x.pages[x.producer];
    if (page.phase.load(std::memory_order_acquire) != Phase::free)
        return Publish::busy;
    for (const auto &cmd : batch.commands) {
        if (const auto *m = std::get_if<Mount>(&cmd)) {
            if (!m->slot.generation || !m->chunk || !m->chunk->geometryRevision || m->chunk->nodes.empty() ||
                m->chunk->leaves.empty())
                throw std::invalid_argument("invalid static mount");
        } else if (!std::get<Unmount>(cmd).slot.generation)
            throw std::invalid_argument("invalid static unmount");
    }
    page.phase.store(Phase::writing, std::memory_order_relaxed);
    // Only the producer destroys stale (superseded) page contents.
    page.commands.assign(batch.commands.begin(), batch.commands.end());
    x.lastEpoch = page.epoch = batch.epoch;
    x.lastTick = page.tick = batch.applyTick;
    page.phase.store(Phase::sealed, std::memory_order_release);
    x.producer ^= 1;
    return Publish::accepted;
}

struct StaticTable::Impl {
    // Epochs are table-local. Do not retain table pointers across leases.
    static inline std::atomic<Tick> nextScene{1};
    const Tick scene = nextScene.fetch_add(1, std::memory_order_relaxed);
    mutable std::atomic<Index> readers{};
    std::vector<Entry> slots;
    std::vector<Lease> retired;
    std::atomic<Tick> first{}, tail{};
    Tick epoch{}, attempt{};
    std::optional<Grid> grid;
    D center{};
    std::vector<Cone> cones;
    std::size_t supplemental{};
    Tick supplementalEpoch{};

    std::span<const Entry> layers() const {
        return std::span{slots}.last(supplemental);
    }

    // Unseen cells, including those just outside this window, have a
    // table-local grid key. Preserve signed cell coordinates in the bit fields.
    static ChunkKey gridKey(glm::i64vec3 c) {
        for (int i = 0; i < 3; ++i)
            if (c[i] < INT32_MIN || c[i] > INT32_MAX)
                throw std::out_of_range("static grid key out of range");
        return {0, 0, none, Index(c.z), Index(c.x), Index(c.y), 0};
    }

    explicit Impl(Grid g, std::size_t capacity) : retired(capacity), grid(g) {
        if (!capacity || !(g.width > 0 && std::isfinite(g.width)) || !finite(g.origin) ||
            !finite(g.origin + g.width * D(g.counts)))
            throw std::invalid_argument("invalid static grid");
        std::size_t n = 1;
        for (int axis = 0; axis < 3; ++axis) {
            const auto count = g.counts[axis];
            if (!count || n > none / count)
                throw std::invalid_argument("invalid grid dimensions");
            n *= count;
        }
        slots.resize(n);
        for (Index z = 0; z < g.counts.z; ++z)
            for (Index y = 0; y < g.counts.y; ++y)
                for (Index x = 0; x < g.counts.x; ++x)
                    slots[index({x, y, z})].key = gridKey({x, y, z});
    }
    Index index(glm::uvec3 p) const { return p.x + grid->counts.x * (p.y + grid->counts.y * p.z); }
    Impl(PlanetCover cover, std::size_t capacity, std::size_t extras)
        : retired(capacity), center(cover.center), supplemental(extras) {
        if (!capacity || cover.catalog.empty() || extras >= none ||
            cover.catalog.size() >= none - extras || !finite(center))
            throw std::invalid_argument("invalid planet cover");
        slots.resize(cover.catalog.size() + extras);
        for (Index face = 0; face < 6; ++face)
            cones.emplace_back(ChunkKey{cover.catalog.front().world, 0, face, 0, 0, 0, 0}, none);
        for (Index slot = 0; slot < cover.catalog.size(); ++slot) {
            const auto key = cover.catalog[slot];
            planet::Tile{key.face, key.level, key.x, key.y}.validate();
            if (key.world != cover.catalog.front().world)
                throw std::invalid_argument("multiple planetary worlds in one table");
            Index i = key.face;
            for (Index level = 1; level <= key.level; ++level) {
                if (cones[i].children == none) {
                    if (cones.size() >= none - 4)
                        throw std::length_error("static cover index exhausted");
                    const auto parent = cones[i].key;
                    cones[i].children = Index(cones.size());
                    for (Index child = 0; child < 4; ++child)
                        cones.emplace_back(ChunkKey{key.world, 0, key.face, level,
                                                    2 * parent.x + (child & 1u), 2 * parent.y + (child >> 1),
                                                    0},
                                           i);
                }
                const auto shift = key.level - level;
                i = cones[i].children + ((key.x >> shift) & 1u) + 2 * ((key.y >> shift) & 1u);
            }
            cones[i].key = slots[slot].key = key;
            slots[slot].node = i;
        }
    }

    // Stage just the affected paths. Area in level-24 units allows us to
    // reject overlapping LODs and incomplete parent/child replacements.
    bool stageCone(Index i, Index slot, bool mount) {
        auto area = cones[i].full();
        for (auto k = i; k != none; k = cones[k].parent) {
            auto &node = cones[k];
            if (node.attempt != attempt) {
                node.attempt = attempt;
                node.stagedActive = node.active;
                node.stagedArea = node.area;
            }
            if (k == i) {
                if (node.stagedActive != (mount ? none : slot))
                    return false;
                node.stagedActive = mount ? slot : none;
            }
            if (mount)
                node.stagedArea += area;
            else
                node.stagedArea -= area;
        }
        return true;
    }
    bool validLod(Index i) const {
        for (auto k = i; k != none; k = cones[k].parent) {
            const auto &n = cones[k];
            if (n.stagedArea > n.full() || (n.stagedActive != none && n.stagedArea != n.full()))
                return false;
            if (n.active != none && n.stagedArea && n.stagedArea != n.full())
                return false;
        }
        return true;
    }
    void publishCone(Index i) {
        for (auto k = i; k != none; k = cones[k].parent) {
            auto &n = cones[k];
            n.active = n.stagedActive;
            n.area = n.stagedArea;
        }
    }
    template <class F> bool queryCone(Index i, D mid, D radius, F &f) const {
        const auto &node = cones[i];
        for (const auto n : node.inward)
            if (glm::dot(mid, n) + glm::dot(radius, glm::abs(n)) < -1.e-7)
                return true;
        if (node.active != none)
            return f(slots[node.active]);
        if (!node.area)
            return false;
        for (Index j = 0; j < 4; ++j)
            if (!queryCone(node.children + j, mid, radius, f))
                return false;
        return true;
    }
    template <class F> bool query(D lo, D hi, F &f) const {
        if (!grid) {
            const D mid = (lo - center) * .5 + (hi - center) * .5, radius = (hi - lo) * .5;
            for (Index i = 0; i < 6; ++i)
                if (!queryCone(i, mid, radius, f))
                    return false;
            return true;
        }
        const auto &g = *grid;
        lo -= g.origin;
        hi -= g.origin;
        if (glm::any(glm::lessThan(lo, D(0))) || glm::any(glm::greaterThan(hi, D(g.counts) * g.width)))
            return false;
        const auto a = splitPosition(lo, g.width), b = splitPosition(hi, g.width);
        glm::uvec3 begin(a.region), end(b.region);
        for (unsigned i = 0; i < 3; ++i) {
            if (begin[i] && a.offset[i] == 0.)
                --begin[i];
            end[i] = std::min(end[i], g.counts[i] - 1);
        }
        for (Index z = begin.z; z <= end.z; ++z)
            for (Index y = begin.y; y <= end.y; ++y)
                for (Index x = begin.x; x <= end.x; ++x)
                    if (!f(slots[index({x, y, z})]))
                        return false;
        return true;
    }
    RayResult search(const WorldRay &, double radius) const;
    void gridRay(RaySearch &s, glm::uvec3 low, glm::uvec3 high, Interval segment) const;
    void planetRay(RaySearch &s, Index firstNode, Index count, Interval segment) const;
};

StaticTable::StaticTable(Grid grid, std::size_t capacity) : impl_(std::make_unique<Impl>(grid, capacity)) {
}
StaticTable::StaticTable(PlanetCover cover, std::size_t capacity)
    : StaticTable(cover, capacity, 0) {
}
StaticTable::StaticTable(PlanetCover cover, std::size_t capacity, std::size_t extras)
    : impl_(std::make_unique<Impl>(cover, capacity, extras)) {
}
StaticTable::~StaticTable() {
    assert(!impl_->readers.load());
}

std::size_t StaticTable::reclaim() {
    auto &x = *impl_;
    const auto first = x.first.load(std::memory_order_relaxed);
    const auto tail = x.tail.load(std::memory_order_acquire);
    for (auto i = first; i != tail; ++i)
        x.retired[i % x.retired.size()].reset();
    x.first.store(tail, std::memory_order_release);
    return std::size_t(tail - first);
}

Commit commit(StaticTable &table, PagePair &pair, Tick tick) {
    auto &queue = *pair.impl_;
    auto &page = queue.pages[queue.consumer];
    if (page.phase.load(std::memory_order_acquire) != Phase::sealed)
        return Commit::empty;
    if (page.tick > tick)
        return Commit::deferred;
    auto &x = *table.impl_;
    Index idle = 0;
    if (!x.readers.compare_exchange_strong(idle, writing, std::memory_order_acquire))
        return Commit::readersActive;
    page.phase.store(Phase::reading, std::memory_order_relaxed);
    struct Guard {
        StaticTable::Impl &table;
        PagePair::Impl &queue;
        Page &page;
        bool keep{};
        ~Guard() {
            page.phase.store(keep ? Phase::sealed : Phase::free, std::memory_order_release);
            if (!keep)
                queue.consumer ^= 1;
            table.readers.store(0, std::memory_order_release);
            table.readers.notify_all();
        }
    } guard{x, queue, page};
    if (page.epoch <= x.epoch)
        return Commit::superseded;
    if (x.attempt == UINT64_MAX)
        throw std::overflow_error("static transaction counter exhausted");
    ++x.attempt;
    std::size_t needed = 0;
    for (const auto &cmd : page.commands) {
        const auto *m = std::get_if<Mount>(&cmd);
        const Slot slot = m ? m->slot : std::get<Unmount>(cmd).slot;
        if (slot.index >= x.slots.size())
            throw std::out_of_range("invalid static slot");
        auto &e = x.slots[slot.index];
        if (e.attempt != x.attempt) {
            e.attempt = x.attempt;
            e.stagedGeneration = e.generation;
            e.stagedKey = e.key;
            e.stagedMount = bool(e.chunk);
        }
        if (e.stagedGeneration != slot.generation || e.stagedMount == bool(m))
            return Commit::superseded;
        if (m) {
            if (e.node != none && e.key != m->chunk->key)
                return Commit::superseded;
            if (!x.grid && m->chunk->key.world != x.cones.front().key.world)
                throw std::invalid_argument("static geometry belongs to another planet");
            if (x.grid) {
                const auto &g = *x.grid;
                const Index xy = g.counts.x * g.counts.y;
                const D lo = g.origin + g.width * D(slot.index % g.counts.x,
                                                    slot.index / g.counts.x % g.counts.y, slot.index / xy);
                const D hi = lo + g.width;
                // Grid cooking partitions triangles by cell. A neighbouring
                // tile touching just the common border cannot cover this slot.
                if (glm::any(glm::lessThan(m->chunk->lo, lo - D(1.e-7))) ||
                    glm::any(glm::greaterThan(m->chunk->hi, hi + D(1.e-7))))
                    throw std::invalid_argument("static geometry outside destination grid cell");
            }
            e.stagedKey = m->chunk->key;
        } else {
            if (e.stagedKey != std::get<Unmount>(cmd).key)
                return Commit::superseded;
            if (e.stagedGeneration == UINT64_MAX)
                throw std::overflow_error("static generation exhausted");
            ++e.stagedGeneration;
            ++needed;
        }
        e.stagedMount = bool(m);
        if (e.node != none && !x.stageCone(e.node, slot.index, bool(m)))
            return Commit::superseded;
    }
    if (!x.grid)
        for (const auto &cmd : page.commands) {
            auto i = std::visit([](const auto &c) { return c.slot.index; }, cmd);
            if (!x.validLod(x.slots[i].node))
                return Commit::superseded;
        }
    auto tail = x.tail.load(std::memory_order_relaxed);
    if (needed > x.retired.size())
        return Commit::insufficientCapacity;
    if (needed > x.retired.size() - (tail - x.first.load(std::memory_order_acquire))) {
        guard.keep = true;
        return Commit::retirementFull;
    }
    // No throwing operation and no deletion of an owned chunk after preflight.
    for (auto &cmd : page.commands) {
        const auto index = std::visit([](const auto &c) { return c.slot.index; }, cmd);
        auto &e = x.slots[index];
        if (auto *m = std::get_if<Mount>(&cmd))
            e.chunk = std::move(m->chunk);
        else
            x.retired[tail++ % x.retired.size()] = std::move(e.chunk);
        e.changed = page.epoch;
        e.generation = e.stagedGeneration;
        e.key = e.stagedKey;
        if (e.node != none)
            x.publishCone(e.node);
        else if (!x.grid)
            x.supplementalEpoch = page.epoch;
    }
    x.epoch = page.epoch;
    x.tail.store(tail, std::memory_order_release);
    return Commit::applied;
}

StaticView::StaticView(const StaticTable &table) : owner_(table) {
    auto &readers = owner_.impl_->readers;
    auto count = readers.load(std::memory_order_relaxed);
    for (;;) {
        if (count == writing) {
            readers.wait(writing, std::memory_order_relaxed);
            count = readers.load(std::memory_order_relaxed);
            continue;
        }
        assert(count < writing - 1);
        if (readers.compare_exchange_weak(count, count + 1, std::memory_order_acquire))
            break;
    }
}
StaticView::~StaticView() {
    owner_.impl_->readers.fetch_sub(1, std::memory_order_release);
}
Tick StaticView::scene() const {
    return owner_.impl_->scene;
}
Tick StaticView::epoch() const {
    return owner_.impl_->epoch;
}

bool StaticView::unchanged(const Sweep &s, Tick since) const {
    // A removed span no longer has bounds here. Invalidate saved contacts on
    // every supplemental publication, including a last-page unmount.
    if (owner_.impl_->supplementalEpoch > since)
        return false;
    auto stable = [since](const Entry &e) { return e.chunk && e.changed <= since; };
    return owner_.impl_->query(glm::min(s.start, s.end) - double(s.radius),
                               glm::max(s.start, s.end) + double(s.radius), stable);
}

Coverage StaticView::coverage(const Sweep &s) const {
    auto mounted = [](const Entry &e) { return bool(e.chunk); };
    return owner_.impl_->query(glm::min(s.start, s.end) - double(s.radius),
                               glm::max(s.start, s.end) + double(s.radius), mounted)
               ? Coverage::ready
               : Coverage::pending;
}

void StaticView::visit(D lo, D hi, void *context, Visitor callback) const {
    auto visitChunk = [&](const Entry &e) {
        if (!e.chunk)
            return false;
        struct Context {
            void *arg;
            Visitor call;
            const CookedChunk &chunk;
        } data{context, callback, *e.chunk};
        rigid::visit(*e.chunk, lo, hi, &data, [](void *ptr, const WorldTriangle &tri) {
            auto &d = *static_cast<Context *>(ptr);
            d.call(d.arg, d.chunk, tri);
        });
        return true;
    };
    if (!owner_.impl_->query(lo, hi, visitChunk))
        throw std::logic_error("triangle query outside ready coverage");
    for (const auto &e : owner_.impl_->layers()) {
        if (e.chunk && !glm::any(glm::lessThan(e.chunk->hi, lo)) &&
            !glm::any(glm::greaterThan(e.chunk->lo, hi)))
            visitChunk(e);
    }
}

void StaticTable::Impl::gridRay(RaySearch &s, glm::uvec3 low, glm::uvec3 high, Interval range) const {
    if (range.begin > s.limit())
        return;
    const auto d = high - low;
    if (d == glm::uvec3(1)) {
        s.test(slots[index(low)], range);
        return;
    }
    const int axis = d.x >= d.y && d.x >= d.z ? 0 : (d.y >= d.z ? 1 : 2);
    auto end = high, start = low;
    const Index k = low[axis] + d[axis] / 2;
    start[axis] = end[axis] = k;
    const auto offset = s.ray.origin[axis] - grid->origin[axis] - k * grid->width;
    const auto slope = s.ray.direction[axis];
    Interval left = range, right = range;
    const bool a = clip(left, s.radius - offset, -slope), b = clip(right, s.radius + offset, slope);
    if (a && slope >= 0)
        gridRay(s, low, end, left);
    if (b)
        gridRay(s, start, high, right);
    if (a && slope < 0)
        gridRay(s, low, end, left);
}

void StaticTable::Impl::planetRay(RaySearch &s, Index firstNode, Index count, Interval segment) const {
    struct Visit {
        Interval range;
        Index index;
    };
    std::array<Visit, 6> ordered;
    unsigned size = 0;
    for (Index i = firstNode; i < firstNode + count; ++i) {
        const auto &node = cones[i];
        Interval range = segment;
        const auto outside = [&](D n) {
            return !clip(range, glm::dot(s.ray.origin - center, n) + s.radius + 1.e-7,
                         glm::dot(s.ray.direction, n));
        };
        if (std::ranges::any_of(node.inward, outside))
            continue;
        unsigned pos = size++;
        while (pos && ordered[pos - 1].range.begin > range.begin) {
            ordered[pos] = ordered[pos - 1];
            --pos;
        }
        ordered[pos] = {range, i};
    }
    for (unsigned j = 0; j < size; ++j) {
        const auto [interval, i] = ordered[j];
        if (interval.begin > s.limit())
            break;
        const auto &node = cones[i];
        if (node.active != none)
            s.test(slots[node.active], interval);
        else if (!node.area)
            s.pending(interval.begin, node.key);
        else
            planetRay(s, node.children, 4, interval);
    }
}

RayResult StaticTable::Impl::search(const WorldRay &ray, double radius) const {
    const double len = glm::length(ray.direction);
    if (!finite(ray.origin) || !(len > 0 && std::isfinite(len)) ||
        !(ray.maxDistance >= 0 && std::isfinite(ray.maxDistance)))
        throw std::invalid_argument("invalid static ray");
    RaySearch s{{ray.origin, ray.direction / len, ray.maxDistance}, radius, {}, {}};
    Interval range{0, ray.maxDistance};
    if (grid) {
        const auto &g = *grid;
        const D p = ray.origin - g.origin;
        const D size = g.width * D(g.counts);
        int exitAxis = -1;
        for (int i = 0; i < 3; ++i) {
            if (p[i] < radius || p[i] > size[i] - radius) {
                D outside = p;
                outside[i] += p[i] < radius ? -radius : radius;
                return Pending{gridKey(splitPosition(outside, g.width).region)};
            }
            const double v = s.ray.direction[i];
            if (v != 0) {
                const double boundary = ((v > 0 ? size[i] - radius : radius) - p[i]) / v;
                if (boundary < range.end) {
                    range.end = boundary;
                    exitAxis = i;
                }
            }
        }
        gridRay(s, glm::uvec3(0), g.counts, range);
        if (exitAxis >= 0 && !s.hit) {
            auto cell = splitPosition(p + range.end * s.ray.direction, g.width).region;
            cell[exitAxis] = s.ray.direction[exitAxis] > 0 ? std::int64_t(g.counts[exitAxis]) : -1;
            s.pending(range.end, gridKey(cell));
        }
    } else {
        planetRay(s, 0, 6, range);
        for (const auto &e : layers())
            if (e.chunk)
                s.test(e, range);
    }
    if (s.missing && (!s.hit || s.firstUnknown <= s.hit->distance))
        return *s.missing;
    if (s.hit)
        return *s.hit;
    return Miss{};
}

RayResult cast(const StaticView &view, const WorldRay &ray) {
    return view.owner_.impl_->search(ray, 0.);
}

RayResult cast(const StaticView &view, const WorldSphereSweep &ball) {
    if (!(ball.radius > 0 && std::isfinite(ball.radius)))
        throw std::invalid_argument("invalid sphere cast radius");
    return view.owner_.impl_->search({ball.origin, ball.direction, ball.maxDistance}, ball.radius);
}
} // namespace omg::physics::rigid
