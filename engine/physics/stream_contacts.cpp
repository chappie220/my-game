#include "engine/physics/rigid_internal.hpp"
#include <tuple>

namespace omg::physics::rigid {
using namespace runtime;
using namespace solver;
namespace {
float squared(V v) {
    return glm::dot(v, v);
}

// Merge adjacent triangles on the same support, including triangles in
// different cells. Feature identity breaks ties, never the provider address.
struct Gather {
    const Properties &body;
    D origin;
    glm::dmat3 local;
    M rotation;
    Surface &surface;

    void accept(Candidate point) {
        for (unsigned i = 0; i < surface.count; ++i) {
            auto &old = surface.data[i];
            // A sphere has one closest point on the union of adjacent
            // coplanar facets. The edge of the other facet is not a second
            // supporting plane and must not produce a sideways impulse.
            if (old.left == point.left && std::holds_alternative<Ball>(body.pieces[point.left].shape) &&
                std::abs(glm::dot(old.plane, point.plane)) > .999999f &&
                std::abs(glm::dot(old.plane, old.point.b - point.point.b)) < 1.e-6f) {
                const V center = rotation * body.pieces[point.left].offset;
                const auto d = squared(point.point.b - center), previous = squared(old.point.b - center);
                if (d < previous || (d == previous && std::tie(point.owner, point.point.feature) <
                                                          std::tie(old.owner, old.point.feature)))
                    old = point;
                return;
            }
            if (squared(old.point.b - point.point.b) < 1.e-10f &&
                glm::dot(old.normal, point.normal) > .99999f) {
                if (std::tie(point.owner, point.point.feature, point.left) <
                    std::tie(old.owner, old.point.feature, old.left))
                    old = point;
                return;
            }
        }
        surface.add(point);
    }

    static void triangle(void *context, const CookedChunk &chunk, const WorldTriangle &tri) {
        auto &g = *static_cast<Gather *>(context);
        const Facet facet = localFacet(tri, g.origin, g.local);
        const bool trigger = g.body.filter.layer == Layer::trigger;
        for (Index i = 0; i < g.body.pieces.size(); ++i) {
            const auto &part = g.body.pieces[i];
            const auto patch = collideFacet(part.shape, g.rotation * part.offset, g.rotation * part.axes,
                                            facet, trigger ? 0.f : skin);
            if (!patch)
                continue;
            for (unsigned j = 0; j < patch->count; ++j) {
                auto point = patch->points[j];
                const auto vertex = point.feature;
                point.feature = tri.feature;
                g.accept({point, patch->normal, i, Index(vertex ^ (vertex >> 32)), chunk.key.object,
                          chunk.geometryRevision,
                          glm::normalize(glm::cross(facet.b - facet.a, facet.c - facet.a))});
            }
        }
    }
};

bool stableOrder(const Candidate &a, const Candidate &b) {
    return std::tie(a.normal.x, a.normal.y, a.normal.z, a.point.a.x, a.point.a.y, a.point.a.z, a.owner,
                    a.point.feature) < std::tie(b.normal.x, b.normal.y, b.normal.z, b.point.a.x, b.point.a.y,
                                                b.point.a.z, b.owner, b.point.feature);
}
} // namespace

Status World::Impl::appendStatic(const StaticView &view, std::span<const Contact> old, Array<Contact> &out,
                                 Solver &solver, Result &result, Budget &used, std::size_t &blocks,
                                 float ratio, unsigned substep) {
    const auto local = glm::transpose(frame.axes);
    const auto initialCount = used.points;
    while (!old.empty() && !old.front().streamed)
        old = old.subspan(1);
    workers.batch(active.size(), [&](std::size_t begin, std::size_t end, auto &) {
        auto prior = old;
        for (auto k = begin; k < end; ++k) {
            const auto &s = states[active[k]];
            const auto i = s.handle.slot;
            const auto &body = properties[i];
            if (body.motion != Motion::dynamic || !(body.filter.mask & 1u))
                continue;
            const D origin = s.current.center + frame.offset(dx[i]);
            const D extent(body.radius + skin);
            auto &surface = pages.surfaces[k];
            surface.count = 0;
            Gather gather{body, origin, local, axes[i], surface};
            while (!prior.empty() && prior.front().a < s.id)
                prior = prior.subspan(1);
            if (substep && !selected[i] && glm::dot(rotations[i], initial[i]) > .99995f) {
                for (const auto &c : prior) {
                    if (c.a != s.id)
                        break;
                    const V a = axes[i] * c.anchorA;
                    const V b = (c.anchorB - base[i]) - dx[i];
                    if (squared(b - a) > .0001f || glm::dot(b - a, c.normal) > skin) {
                        surface.count = 0;
                        break;
                    }
                    surface.add({{a, b, c.feature}, c.normal, c.partA, c.partB, c.b, c.revision});
                }
            }
            surface.reused = surface.count != 0;
            if (!surface.reused)
                view.visit(origin - extent, origin + extent, &gather, Gather::triangle);
        }
    });
    for (std::size_t slot = 0; slot < active.size(); ++slot) {
        const auto &s = states[active[slot]];
        const auto i = s.handle.slot;
        const auto &body = properties[i];
        if (body.motion != Motion::dynamic || !(body.filter.mask & 1u))
            continue;
        auto &surface = pages.surfaces[slot];
        while (!old.empty() && old.front().a < s.id)
            old = old.subspan(1);
        if (surface.reused)
            result.anchorRefreshes += surface.count;
        if (!surface.count)
            continue;
        auto *points = surface.data;
        std::sort(points, points + surface.count, stableOrder);
        if (body.filter.layer == Layer::trigger) {
            for (unsigned j = 0; j < surface.count; ++j) {
                if (std::any_of(points, points + j, [&](auto &p) { return p.owner == points[j].owner; }))
                    continue;
                if (used.events < pages.events.size())
                    pages.events[used.events] = {s.id, points[j].owner, substep};
                ++used.events;
            }
            continue;
        }
        const auto first = used.points;
        used.points += surface.count;
        used.rows += surface.count * 3;
        if (used.points > out.size() || used.points > pages.rows.size())
            continue;
        for (unsigned begin = 0; begin < surface.count;) {
            unsigned end = begin + 1;
            const auto n = points[begin].normal;
            while (end < surface.count && glm::dot(n, points[end].normal) > .99999f)
                ++end;
            if (end - begin > 2) {
                const auto originPoint = points[begin].point.a;
                auto far =
                    std::max_element(points + begin + 1, points + end, [&](const auto &a, const auto &b) {
                        return squared(a.point.a - originPoint) < squared(b.point.a - originPoint);
                    });
                std::swap(points[begin + 1], *far);
            }
            auto &block = pages.blocks[blocks++];
            block = {i,           immovable(),  {body.mass, inverse[i]},      {0, M(0)},
                     n,           Basis(n),     body.material.staticFriction, body.material.dynamicFriction,
                     end - begin, first + begin};
            for (auto j = begin; j < end; ++j) {
                const auto &p = points[j];
                const auto k = first + j;
                auto &row = pages.rows[k];
                row.ra = p.point.a;
                row.rb = base[i] + dx[i] + p.point.b;
                const float gap = glm::dot(p.point.b - p.point.a, n);
                result.maxDepth = std::max(result.maxDepth, -gap);
                row.target = -gap * (gap > 0 ? 1.f / h : soft.biasRate);
                auto &c = out[k];
                c = {s.id,   p.owner,    p.point.feature,
                     p.left, p.right,    glm::transpose(axes[i]) * row.ra,
                     row.rb, n,          0,
                     {},     p.revision, true};
                for (const auto &prior : old) {
                    if (prior.a != s.id)
                        break;
                    if (prior.b != p.owner || prior.feature != c.feature || prior.revision != p.revision ||
                        prior.partA != c.partA || prior.partB != c.partB ||
                        glm::dot(prior.normal, n) < .95f || squared(prior.anchorA - c.anchorA) > .01f)
                        continue;
                    c.support = prior.support * ratio;
                    c.tangent = block.basis.project(Basis(prior.normal).expand(prior.tangent)) * ratio;
                    break;
                }
            }
            solver.prepare(block, out, body.material.restitution);
            for (auto j = begin; j < end; ++j)
                result.warmStarts += pages.rows[first + j].normal > 0;
            begin = end;
        }
    }
    result.required.events = std::max(result.required.events, used.events);
    result.required.points = std::max(result.required.points, used.points);
    result.required.rows = std::max(result.required.rows, used.rows);
    if (used.events > pages.events.size() || used.points > out.size() || used.points > pages.rows.size())
        return Status::insufficientCapacity;
    result.staticPoints = used.points - initialCount;
    result.contacts = used.points;
    return Status::advanced;
}
} // namespace omg::physics::rigid
