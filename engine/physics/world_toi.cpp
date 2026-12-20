#include "engine/physics/rigid_internal.hpp"
#include <tuple>

namespace omg::physics::rigid {
using namespace runtime;
using namespace solver;
namespace {
struct Collision {
    Impact impact;
    Index a, b;
    V armA, armB;
    BodyId idA, idB;
    FeatureId feature;
    Index partA, partB;

    auto order() const {
        return std::tuple{impact.time, std::min(idA, idB), std::max(idA, idB), feature, partA, partB};
    }
};

struct Search {
    float remaining;
    std::optional<Collision> earliest;

    void consider(const Impact &hit, Index a, Index b, BodyId idA, BodyId idB, FeatureId feature, Index partA,
                  Index partB, V centerA, V centerB) {
        Collision event{hit, a, b, hit.a - centerA, hit.b - centerB, idA, idB, feature, partA, partB};
        if (!earliest || event.order() < earliest->order())
            earliest = event;
    }
};

struct StaticSweep {
    Search &search;
    D origin;
    glm::dmat3 local;
    const Properties &body;
    Index slot, immovable;
    M axes;
    V velocity, spin;

    static void triangle(void *context, const CookedChunk &chunk, const WorldTriangle &tri) {
        auto &s = *static_cast<StaticSweep *>(context);
        const auto facet = localFacet(tri, s.origin, s.local);
        for (Index k = 0; k < s.body.pieces.size(); ++k) {
            const auto &part = s.body.pieces[k];
            const V offset = s.axes * part.offset;
            const MovingShape shape{part.shape, offset, s.axes * part.axes, s.velocity, s.spin, offset};
            if (auto hit = sweep(shape, facet, s.search.remaining))
                s.search.consider(*hit, s.slot, s.immovable, s.body.id, chunk.key.object, tri.feature, k, 0,
                                  s.velocity * hit->time, V(0));
        }
    }
};
} // namespace

void World::Impl::updateOrientation(Index i) {
    axes[i] = M(glm::transpose(frame.axes)) * glm::mat3_cast(rotations[i]);
    inverse[i] = axes[i] * properties[i].inverse * glm::transpose(axes[i]);
}

Status World::Impl::integrate(const StepView &view, Result &result) try {
    const auto fixed = immovable();
    const float dt = float(timing.fixedDelta);
    float remaining = h;
    auto mark = [&](Index i) {
        if (!selected[i]) {
            selected[i] = 1;
            ++result.ccdBodies;
        }
    };
    while (remaining > 0) {
        Search search{remaining, {}};
        for (const auto &s : awake()) {
            const auto i = s.handle.slot;
            const auto &p = properties[i];
            if (p.motion != Motion::dynamic || p.filter.layer == Layer::trigger)
                continue;
            const float distance = dt * (glm::length(velocity[i]) + glm::length(spin[i]) * p.radius);
            if (p.continuous || distance > p.halfThickness)
                mark(i);
        }

        const auto pair = [&](Index a, Index b) {
            const auto &x = properties[a], &y = properties[b];
            if ((!responds(x, y) && !responds(y, x)) || x.filter.layer == Layer::trigger ||
                y.filter.layer == Layer::trigger || !(x.filter.mask & y.filter.group) ||
                !(y.filter.mask & x.filter.group))
                return;
            const V d = (base[b] - base[a]) + (dx[b] - dx[a]);
            const V dv = velocity[b] - velocity[a];
            if (glm::any(glm::greaterThan(glm::abs(d), glm::abs(dv) * remaining + x.radius + y.radius)))
                return;
            for (Index i = 0; i < x.pieces.size(); ++i) {
                const auto &left = x.pieces[i];
                const V offsetA = axes[a] * left.offset;
                const MovingShape first{left.shape,  offsetA, axes[a] * left.axes,
                                        velocity[a], spin[a], offsetA};
                for (Index j = 0; j < y.pieces.size(); ++j) {
                    const auto &right = y.pieces[j];
                    const V offsetB = axes[b] * right.offset;
                    const MovingShape second{right.shape, d + offsetB, axes[b] * right.axes,
                                             velocity[b], spin[b],     offsetB};
                    if (auto hit = sweep(first, second, remaining))
                        search.consider(*hit, a, b, x.id, y.id, 0, i, j, velocity[a] * hit->time,
                                        d + velocity[b] * hit->time);
                }
            }
        };

        // Relative motion can select pairs even if neither body is fast
        // alone. A discrete impulse can redirect a fast body before TOI #1.
        for (auto [a, b] : std::span(pages.pairs).first(result.required.pairs)) {
            const auto &x = properties[a], &y = properties[b];
            if (x.filter.layer == Layer::trigger || y.filter.layer == Layer::trigger ||
                !(x.filter.mask & y.filter.group) || !(y.filter.mask & x.filter.group))
                continue;
            const float speed = glm::length(velocity[b] - velocity[a]) + glm::length(spin[a]) * x.radius +
                                glm::length(spin[b]) * y.radius;
            if (speed * dt > std::min(x.halfThickness, y.halfThickness)) {
                if (responds(x, y))
                    mark(a);
                if (responds(y, x))
                    mark(b);
            }
        }
        if (result.ccdBodies) {
            // Impulses may have redirected either endpoint. Refit once per
            // remaining interval, not once per source; include moving targets.
            for (const auto &s : awake()) {
                const auto i = s.handle.slot;
                const auto &p = properties[i];
                if (p.motion == Motion::fixed)
                    continue;
                const V start = base[i] + dx[i], end = start + velocity[i] * remaining;
                const float radius = p.radius + skin;
                tree.update(i, p.id, glm::min(start, end) - radius, glm::max(start, end) + radius,
                            glm::abs(end - start) + skin);
            }
            for (const auto &s : awake()) {
                const auto i = s.handle.slot;
                if (!selected[i])
                    continue;
                const V start = base[i] + dx[i], end = start + velocity[i] * remaining;
                const float radius = properties[i].radius + skin;
                for (auto j : tree.swept(glm::min(start, end) - radius, glm::max(start, end) + radius, hits)) {
                    if (s.id < properties[j].id)
                        pair(i, j);
                    else if (!selected[j])
                        pair(j, i);
                }
            }
        }

        if (view.chunks && result.ccdBodies) {
            for (const auto &s : awake()) {
                const auto i = s.handle.slot;
                const auto &p = properties[i];
                if (!selected[i] || !(p.filter.mask & 1u))
                    continue;
                const D start = s.current.center + frame.offset(dx[i]);
                const D end = start + frame.offset(velocity[i] * remaining);
                const float extent = p.radius + skin;
                if (view({start, end, extent}) == Coverage::pending)
                    return Status::waitingForCoverage;
                StaticSweep test{search,      start,  glm::transpose(frame.axes), p, i, fixed, axes[i],
                                 velocity[i], spin[i]};
                view.chunks->visit(glm::min(start, end) - D(extent), glm::max(start, end) + D(extent), &test,
                                   StaticSweep::triangle);
            }
        }
        if (!search.earliest) {
            if (drift(view, remaining) == Coverage::pending)
                return Status::waitingForCoverage;
            break;
        }
        const auto &hit = *search.earliest;
        for (auto i : {hit.a, hit.b}) {
            if (i != fixed && asleep(i)) {
                wake(i);
                restart = true;
                return Status::advanced;
            }
        }
        if (result.toiEvents == timing.toiBudget)
            return Status::ccdBudgetExhausted;
        const auto &e = *search.earliest;
        const float t = e.impact.time;
        if (t > 0) {
            if (drift(view, t) == Coverage::pending)
                return Status::waitingForCoverage;
            remaining -= t;
            for (const auto &s : awake())
                updateOrientation(s.handle.slot);
        }
        ++result.toiEvents;
        // One hard impact row. It never enters the persistent support cache.
        const auto &a = properties[e.a];
        const bool streamed = e.b == fixed;
        const auto &b = streamed ? a : properties[e.b];
        const bool left = streamed || responds(a, b);
        const bool right = !streamed && responds(b, a);
        const auto n = e.impact.normal;
        Block block{e.a,
                    e.b,
                    left ? Response{a.mass, inverse[e.a]} : Response{0, M(0)},
                    right ? Response{b.mass, inverse[e.b]} : Response{0, M(0)},
                    n,
                    Basis(n),
                    std::sqrt(a.material.staticFriction * b.material.staticFriction),
                    std::sqrt(a.material.dynamicFriction * b.material.dynamicFriction),
                    1,
                    0};
        Row row{};
        row.ra = e.armA;
        row.rb = e.armB;
        std::optional<V> approach;
        if (reports)
            approach = relativeVelocity(block, row);
        const Contact cold{};
        Solver solver{velocity, spin, {&row, 1}, {0, 0}};
        solver.prepare(block, {&cold, 1}, std::max(a.material.restitution, b.material.restitution));
        for (unsigned pass = 0; pass < timing.iterations; ++pass)
            if (solver.solve(block) == Solver::Change::unchanged)
                break;
        if (approach)
            recordImpact(block, row, e.idB, *approach);
    }
    return Status::advanced;
} catch (const SweepExhausted &) {
    return Status::ccdBudgetExhausted;
}
} // namespace omg::physics::rigid
