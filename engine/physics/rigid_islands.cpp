#include "engine/physics/rigid_internal.hpp"
#include <bit>
#include <cassert>

namespace omg::physics::rigid {
using namespace solver;
using namespace runtime;

void World::Impl::collectActive() {
    if (!dirty)
        return;
    active.clear();
    for (Index k = 0; k < states.size(); ++k) {
        const auto i = states[k].handle.slot;
        if (!asleep(i))
            active.push_back(k);
    }
    dirty = false;
}

// Wakes discovered in the trial are provisional until the whole tick commits.
void World::Impl::wake(BodyId root) {
    for (const auto &s : states) {
        auto &island = islands[s.handle.slot];
        if (island.root == root && island.sleeping)
            island.waking = true;
    }
    dirty = stagedWake = true;
}

void World::Impl::rollbackWake() {
    if (stagedWake) {
        for (auto &island : islands)
            island.waking = false;
        stagedWake = false;
        dirty = true;
    }
}

void World::Impl::wakeAll() {
    for (const auto &s : states) {
        auto &island = islands[s.handle.slot];
        if (island.sleeping)
            island.waking = true;
    }
    dirty = stagedWake = true;
}

// External edits take effect at the owner barrier. A support can touch
// several islands without becoming a node of their union-find graph.
void World::Impl::wakeSupport(Index i) {
    const auto root = islands[i].root;
    const auto release = [&](BodyId id) {
        for (const auto &s : states) {
            auto &island = islands[s.handle.slot];
            if (island.root != id)
                continue;
            island.quiet = 0;
            if (island.sleeping) {
                --sleepers;
                island.sleeping = false;
                dirty = true;
            }
        }
    };
    release(root);
    if (sleepers && properties[i].indexed)
        for (auto j : tree.overlaps(i, hits))
            if (asleep(j))
                release(islands[j].root);
}

std::size_t World::Impl::pairs(bool &retry) {
    if (!sleepers)
        return tree.pairs(pages.pairs);

    std::size_t count = 0;
    for (const auto &s : awake()) {
        const auto i = s.handle.slot;
        const auto &p = properties[i];
        if (p.motion == Motion::fixed)
            continue;
        for (auto j : tree.overlaps(i, hits)) {
            const auto &target = properties[j];
            if (asleep(j)) {
                if ((p.filter.group & target.filter.mask) && (target.filter.group & p.filter.mask) &&
                    (p.motion != Motion::kinematic || velocity[i] != V(0) || spin[i] != V(0)) &&
                    narrow(i, j, skin).count) {
                    wake(islands[j].root);
                    retry = true;
                    return 0;
                }
                continue;
            }
            if (target.motion != Motion::fixed && p.id >= target.id)
                continue;
            if (count < pages.pairs.size())
                pages.pairs[count] = p.id < target.id ? Pair{i, j} : Pair{j, i};
            ++count;
        }
    }
    if (count <= pages.pairs.size())
        std::sort(pages.pairs.begin(), pages.pairs.begin() + count, [&](Pair a, Pair b) {
            return a.a == b.a ? properties[a.b].id < properties[b.b].id
                              : properties[a.a].id < properties[b.a].id;
        });
    return count;
}

void World::Impl::partition(std::size_t count, Result &result) {
    result.islands = 0;
    small.clear();
    for (const auto &s : awake()) {
        const auto i = s.handle.slot;
        auto &node = islands[i];
        node.parent = i;
        node.size = 1;
        node.mask = 0;
        node.begin = node.end = 0;
        node.stable = true;
        node.supported = false;
    }
    const auto find = [&](Index i) {
        while (islands[i].parent != i) {
            islands[i].parent = islands[islands[i].parent].parent;
            i = islands[i].parent;
        }
        return i;
    };
    for (const auto &block : std::span(pages.blocks).first(count)) {
        if (!block.left.mass || !block.right.mass)
            continue;
        auto a = find(block.a), b = find(block.b);
        if (a == b)
            continue;
        if (properties[a].id > properties[b].id)
            std::swap(a, b);
        islands[b].parent = a;
        islands[a].size += islands[b].size;
    }
    for (const auto &s : awake()) {
        const auto i = s.handle.slot;
        if (!properties[i].mass)
            continue;
        const Index root = find(i);
        if (root == i)
            ++result.islands;
        islands[i].parent = root;
    }
}

void World::Impl::solve(Solver &solver, std::size_t count, Array<Contact> &out, Result &result) {
    partition(count, result);
    auto &p = pages;
    const auto rootOf = [&](const Block &b) { return islands[b.left.mass ? b.a : b.b].parent; };
    // Small islands run to completion on one lane. Colour large graphs
    // globally, reserving a separate phase for debris reading moving cores.
    Index colors = 0;
    constexpr Index serial = UINT32_MAX;
    for (Index k = 0; k < count; ++k) {
        const auto &b = p.blocks[k];
        auto &root = islands[rootOf(b)];
        if (root.size < policy.colorThreshold && properties[root.parent].filter.layer != Layer::debris) {
            ++root.end;
            p.color[k] = serial;
            continue;
        }
        const auto a = b.left.mass ? b.a : b.b;
        const auto j = b.right.mass ? b.b : a;
        Index color = std::countr_one(islands[a].mask | islands[j].mask);
        if (color < 64) {
            islands[a].mask |= std::uint64_t{1} << color;
            islands[j].mask |= std::uint64_t{1} << color;
        } else {
            // An arbitrarily high degree is legal. Spill to exclusive colours.
            color = colors;
        }
        colors = std::max(colors, color + 1);
        p.color[k] = color;
    }
    // A one-way endpoint must never read a core during a core write.
    Index coreColors = 0;
    for (Index k = 0; k < count; ++k)
        if (p.color[k] != serial && properties[rootOf(p.blocks[k])].filter.layer != Layer::debris)
            coreColors = std::max(coreColors, p.color[k] + 1);
    Index cursor = 0;
    for (const auto &s : awake()) {
        auto i = s.handle.slot;
        auto &n = islands[i];
        if (n.end) {
            small.push_back(i);
            const Index length = n.end;
            n.begin = n.end = cursor;
            cursor += length;
        }
    }
    // Debris uses a disjoint interval of colours.
    colors = coreColors;
    for (Index k = 0; k < count; ++k) {
        if (p.color[k] == serial)
            continue;
        if (properties[rootOf(p.blocks[k])].filter.layer == Layer::debris) {
            p.color[k] += coreColors;
            colors = std::max(colors, p.color[k] + 1);
        }
    }
    result.colors = std::max(result.colors, std::size_t(colors));
    std::fill_n(p.offsets.begin(), colors + 1, 0u);
    for (Index k = 0; k < count; ++k)
        if (p.color[k] != serial)
            ++p.offsets[p.color[k]];
    for (Index c = 0; c < colors; ++c) {
        auto length = p.offsets[c];
        p.offsets[c] = cursor;
        cursor += length;
    }
    for (Index k = 0; k < count; ++k) {
        auto &head = p.color[k] == serial ? islands[rootOf(p.blocks[k])].end : p.offsets[p.color[k]];
        p.order[head++] = k;
    }
    auto block = [&](Index k) -> Block & { return p.blocks[p.order[k]]; };
    if (!small.empty())
        workers.batch(small.size(), [&](std::size_t lo, std::size_t hi, auto &) {
            for (auto i = lo; i < hi; ++i) {
                const auto &island = islands[small[i]];
                for (auto k = island.begin; k < island.end; ++k)
                    solver.warm(block(k));
                for (unsigned iteration = 0; iteration < timing.iterations; ++iteration) {
                    bool changed = false;
                    for (auto k = island.begin; k < island.end; ++k)
                        changed |= solver.solve(block(k)) == Solver::Change::applied;
                    if (!changed)
                        break;
                }
                for (auto k = island.begin; k < island.end; ++k)
                    solver.save(block(k), out);
            }
        });
    if (!colors)
        return;
    const bool wide = policy.simd && wideAvailable();
    const Index start = small.empty() ? 0 : islands[small.back()].end;
    // Warm starts only add impulses, in a fixed order.
    for (Index k = start; k < count; ++k)
        solver.warm(block(k));
    for (unsigned pass = 0; pass < timing.iterations; ++pass) {
        Index first = start;
        for (Index c = 0; c < colors; ++c) {
            const Index end = p.offsets[c];
            const Index packs = (end - first + 3) / 4;
            if (wide && pass == 0)
                result.wideBatches += (end - first) / 4;
            workers.batch(packs, [&](std::size_t lo, std::size_t hi, std::pmr::memory_resource &page) {
                auto four = std::pmr::polymorphic_allocator<Block *>{&page}.allocate(4);
                for (auto i = lo; i < hi; ++i) {
                    const auto k = first + Index(i * 4);
                    if (wide && k + 4 <= end) {
                        for (Index j = 0; j < 4; ++j)
                            four[j] = &block(k + j);
                        solver.solve4(four);
                    } else {
                        for (auto j = k; j < std::min(k + 4, end); ++j)
                            solver.solve(block(j));
                    }
                }
            });
            first = end;
        }
    }
    for (Index k = start; k < count; ++k)
        solver.save(block(k), out);
}

void World::Impl::rest(Result &result, std::size_t count, const Gravity &gravity) {
    for (const auto &b : std::span(pages.blocks).first(count)) {
        if (b.left.mass && b.right.mass)
            continue;
        const auto i = b.left.mass ? b.a : b.b;
        const auto support = b.left.mass ? b.b : b.a;
        auto &root = islands[islands[i].parent];
        if (velocity[support] != V(0) || spin[support] != V(0) ||
            (support != immovable() && properties[support].mass))
            root.stable = false;
        for (std::size_t k = b.first; k < b.first + b.count; ++k)
            root.supported |= pages.rows[k].normal > 0;
    }
    const auto dt = timing.fixedDelta;
    for (const auto &s : awake()) {
        const auto i = s.handle.slot;
        auto &node = islands[i];
        auto &root = islands[node.parent];
        if (node.waking) {
            node.sleeping = node.waking = false;
            --sleepers;
            node.quiet = 0;
        }
        const auto id = properties[node.parent].id;
        if (node.root != id)
            node.quiet = 0;
        node.root = id;
        root.stable &= properties[i].allowSleep && glm::dot(s.velocity, s.velocity) < .0001f &&
                       glm::dot(s.spin, s.spin) < .0004f;
        root.quiet = std::min(root.quiet, node.quiet);
    }
    for (auto &s : awake()) {
        auto &node = islands[s.handle.slot];
        if (!properties[s.handle.slot].mass)
            continue;
        auto &root = islands[node.parent];
        if (s.handle.slot == node.parent)
            root.quiet = policy.sleeping && root.stable && root.supported && !gravity.movingFrame()
                             ? root.quiet + dt
                             : 0.;
        node.quiet = root.quiet;
        if (node.quiet + 1.e-12 >= .5) {
            node.sleeping = true;
            const auto i = s.handle.slot;
            spin[i] = velocity[i] = s.spin = s.velocity = V(0);
            base[i] += dx[i];
            dx[i] = V(0);
            updateOrientation(i);
            const auto &p = properties[i];
            V lo(std::numeric_limits<float>::max()), hi(-lo);
            for (const auto &part : p.pieces) {
                const auto box = bounds(part.shape, axes[i] * part.axes);
                const auto center = axes[i] * part.offset;
                lo = glm::min(lo, center + box.lo);
                hi = glm::max(hi, center + box.hi);
            }
            tree.update(i, p.id, base[i] + lo - skin, base[i] + hi + skin, V(skin));
            s.previous = s.current;
            ++sleepers;
            dirty = true;
        } else
            ++result.active;
    }
    result.sleeping = sleepers;
    priorGravity = gravity;
    stagedWake = false;
}
} // namespace omg::physics::rigid
