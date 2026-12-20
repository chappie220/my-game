#pragma once
#include "engine/physics/continuous.hpp"
#include "engine/physics/dynamic_tree.hpp"
#include "engine/physics/rigid_solver.hpp"
#include "engine/physics/rigid_workers.hpp"
#include "engine/physics/static_stream.hpp"
#include <algorithm>
#include <ranges>

namespace omg::physics::rigid {
namespace runtime {
using namespace solver;
using Index = std::uint32_t;
using D = glm::dvec3;
template <class T> using Array = std::pmr::vector<T>;
constexpr float skin = .0005f;

struct Properties {
    BodyId id;
    bool indexed, continuous, allowSleep;
    bool shapeChanged = true;
    float halfThickness;
    Geometry geometry;
    std::span<const Piece> pieces;
    M inverse;
    float mass, radius;
    Motion motion;
    Filter filter;
    Material material;
};
inline bool responds(const Properties &body, const Properties &other) {
    return body.mass > 0 && (other.filter.layer != Layer::debris || body.filter.layer == Layer::debris);
}

// Buffers are sized once, indexed by count and reset by moving the cursors.
// Contact history and event publication have separate committed pages.
struct Candidate {
    Point point;
    V normal;
    Index left, right;
    BodyId owner{};
    std::uint64_t revision{};
    V plane{};
};

// A compound may expose several child manifolds. Retain the deepest point,
// then maximize the covered area when a fifth candidate joins the set.
struct Surface {
    Candidate data[5];
    unsigned count{};
    bool reused{};
    void add(Candidate point) {
        data[count] = point;
        if (count < 4) {
            ++count;
            return;
        }
        auto gap = [](const Candidate &p) { return glm::dot(p.normal, p.point.b - p.point.a); };
        const float deepest = gap(*std::ranges::min_element(data, {}, gap));
        const auto supports =
            std::ranges::count_if(data, [&](const Candidate &p) { return gap(p) <= deepest + 1.e-6f; });
        float best = -1;
        unsigned discard = 0;
        for (unsigned i = 0; i < 5; ++i) {
            if (supports == 1 && gap(data[i]) == deepest)
                continue;
            V p[4];
            unsigned k = 0;
            for (unsigned j = 0; j < 5; ++j)
                if (j != i)
                    p[k++] = data[j].point.a;
            float area = 0;
            for (unsigned j = 0; j < 4; ++j)
                area += glm::length(glm::cross(p[(j + 1) % 4] - p[j], p[(j + 2) % 4] - p[j]));
            if (area > best) {
                best = area;
                discard = i;
            }
        }
        data[discard] = point;
    }
};
struct Pages {
    Array<Pair> pairs;
    Array<Contact> first, second;
    Array<Row> rows;
    Array<Block> blocks;
    Array<Event> events;
    Array<Surface> surfaces;
    Array<Index> order, color, offsets;
    Pages(Budget b, std::size_t bodies, std::pmr::memory_resource &r)
        : pairs(b.pairs, &r), first(b.points, &r), second(b.points, &r), rows(b.rows / 3, &r),
          blocks(b.rows / 3, &r), events(b.events, &r), surfaces(std::max(bodies, b.pairs), &r),
          order(b.rows / 3, &r), color(b.rows / 3, &r), offsets(b.rows / 3 + 2, &r) {}
};

struct ImpactPages {
    Array<CollisionReport> staged, published;
    Array<V> relative;
    explicit ImpactPages(std::pmr::memory_resource &r) : staged(&r), published(&r), relative(&r) {}
    void prepare(const Pages &, Schedule);
};

struct Island {
    BodyId root;
    double quiet{};
    bool sleeping{}, waking{};
    Index head = UINT32_MAX, next = UINT32_MAX;
    Index parent{}, size{}, begin{}, end{};
    std::uint64_t mask{};
    bool supported{}, stable{};
};
struct ProxyBounds {
    V lo, hi, margin;
};
struct StepView {
    const CoverageQuery *custom;
    const StaticView *chunks;
    Coverage operator()(const Sweep &s) const { return chunks ? chunks->coverage(s) : (*custom)(s); }
};
inline Facet localFacet(const WorldTriangle &tri, D origin, const glm::dmat3 &local) {
    return {V(local * (tri.a - origin)), V(local * (tri.b - origin)), V(local * (tri.c - origin))};
}
} // namespace runtime

struct World::Impl {
    using Index = runtime::Index;
    using V = solver::V;
    using M = solver::M;
    using D = glm::dvec3;
    using Surface = runtime::Surface;
    using Properties = runtime::Properties;
    using Pages = runtime::Pages;
    using Softness = solver::Softness;
    using Solver = solver::Solver;
    using StepView = runtime::StepView;
    template <class T> using Array = std::pmr::vector<T>;
    std::pmr::memory_resource &resource;
    ResourceStore<BodyId, RigidTag> handles;
    Array<Properties> properties;
    Array<State> states;
    Array<V> base, dx, velocity, spin;
    Array<glm::quat> rotations, initial;
    Array<M> axes, inverse;
    Array<unsigned char> selected;
    Array<runtime::Island> islands;
    Array<runtime::ProxyBounds> boundsPage;
    Array<Index> active, small;
    Execution policy{};
    std::optional<Gravity> priorGravity;
    bool dirty = true;
    std::size_t sleepers{};
    runtime::Workers workers;

    auto awake() {
        return active | std::views::transform([this](Index j) -> State & { return states[j]; });
    }
    Index lookup(BodyHandle) const;
    void wake(Index);
    void indexAtRest(const State &);
    bool crossesSleeper(Index, Index) const;
    bool asleep(Index i) const { return islands[i].sleeping && !islands[i].waking; }
    void collectActive();
    void partition(std::size_t count, Result &);
    void solve(Solver &, std::size_t, Array<Contact> &, Result &);
    void rest(Result &, std::size_t, const Gravity &);
    void invalidate(BodyId id);
    std::size_t pairs(bool &restart);
    bool restart{};
    bool stagedWake{};
    void rollback();
    void wakeAll();
    void wakeSupport(Index);
    Array<Contact> history;
    Array<Event> events;
    Array<Index> hits;
    DynamicTree tree;
    // Solver proxies are speculative and may be redirected by CCD. This
    // world-axis index belongs only to the committed previous/current pair.
    DynamicTree committed;
    D queryOrigin{};
    std::uint64_t revision{};
    void indexPublished(const State &);
    State *findPublished(BodyHandle);
    Pages pages;
    LocalFrame frame;
    std::optional<D> anchor;
    Schedule timing;
    Softness soft{};
    float h{}, lastH{};
    std::size_t cached{}, published{};
    bool completePatches{};

    Impl(std::size_t n, Budget b, std::pmr::memory_resource &r)
        : resource(r), properties(n, &r), states(&r), base(n, &r), dx(n, &r), velocity(n + 1, &r),
          spin(n + 1, &r), rotations(n, &r), initial(n, &r), axes(n, &r), inverse(n, &r), selected(n, &r),
          islands(n, &r), boundsPage(n, &r), active(&r), small(&r), history(b.points, &r),
          events(b.events, &r), hits(n, &r), tree(n, r), committed(n, r), pages(b, n, r) {
        states.reserve(n);
        active.reserve(n);
        small.reserve(n);
    }

    void resetTrial();
    void predict(const Gravity &, bool index);
    bool refresh(std::span<const Contact>, Array<Contact> &, Result &, std::size_t);
    Surface narrow(Index a, Index b, float band) const;
    Status build(std::span<const Contact> old, Array<Contact> &out, Solver &solver, Result &result,
                 Budget &used, std::size_t &blocks, float ratio, unsigned substep);
    Coverage drift(const StepView &, float);
    Status integrate(const StepView &, Result &);
    Status appendStatic(const StaticView &, std::span<const Contact>, Array<Contact> &, Solver &, Result &,
                        Budget &, std::size_t &, float, unsigned);
    Index immovable() const { return static_cast<Index>(properties.size()); }
    void updateOrientation(Index);
    void freeze();
    std::optional<std::uint64_t> staticEpoch;
    std::uint64_t scene{};
    void commit(Array<Contact> &last, Budget used);
    std::optional<runtime::ImpactPages> reports;
    V relativeVelocity(const solver::Block &, const solver::Row &) const;
    void recordImpact(const solver::Block &, const solver::Row &, BodyId other, V relative);
    void solveTracked(Solver &, std::size_t, Array<Contact> &, Result &);
};

} // namespace omg::physics::rigid
