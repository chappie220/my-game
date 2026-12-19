#include "engine/physics/continuous.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace omg::physics::rigid {
namespace {
using V = glm::vec3;
using R = glm::mat3;
using Result = std::optional<Patch>;
using Id = std::uint64_t;
constexpr float epsilon = 1.e-6f;
constexpr float parallel = 1.e-10f;
constexpr float infinity = std::numeric_limits<float>::infinity();
float squared(V v) { return glm::dot(v, v); }

Result reversed(Result patch) {
    if (patch) {
        patch->normal = -patch->normal;
        for (unsigned i = 0; i < patch->count; ++i)
            std::swap(patch->points[i].a, patch->points[i].b);
    }
    return patch;
}

struct Segment {
    V a, b;
};
struct Round {
    Segment core;
    float radius;
};
Round rounded(const Shape &s, V p, const R &r) {
    if (const auto *ball = std::get_if<Ball>(&s))
        return {{p, p}, ball->radius};
    const auto &capsule = std::get<Capsule>(s);
    const V d = capsule.halfLength * r[2];
    return {{p - d, p + d}, capsule.radius};
}

Segment closest(Segment x, Segment y) {
    const V d = x.b - x.a, e = y.b - y.a, w = x.a - y.a;
    const float dd = squared(d), ee = squared(e);
    const float de = glm::dot(d, e), dw = glm::dot(d, w), ew = glm::dot(e, w);
    float t = 0, u = 0;
    if (ee == 0) {
        if (dd > 0)
            t = std::clamp(-dw / dd, 0.f, 1.f);
    } else {
        if (dd > 0) {
            // Cross products retain the small angle lost in dd*ee - de*de.
            const V axis = glm::cross(d,e);
            const float det = squared(axis);
            if (det > 0)
                t = std::clamp(glm::dot(glm::cross(e,w),axis) / det, 0.f, 1.f);
        }
        u = std::clamp((de * t + ew) / ee, 0.f, 1.f);
        if (dd > 0)
            t = std::clamp((de * u - dw) / dd, 0.f, 1.f);
    }
    return {x.a + t * d, y.a + u * e};
}

Result roundPair(Round a, Round b, float skin) {
    const auto p = closest(a.core, b.core);
    const float distance2 = squared(p.b - p.a), reach = a.radius + b.radius + skin;
    if (distance2 > reach * reach)
        return std::nullopt;
    if (distance2 == 0)
        throw std::domain_error("coincident rounded cores have no unique contact normal");
    const V n = (p.b - p.a) / std::sqrt(distance2);
    auto feature = [](Segment s, V v) { return v == s.a ? 1u : v == s.b ? 2u : 3u; };
    const Id id = feature(a.core, p.a) * 4 + feature(b.core, p.b);
    return Patch{n, 1, {{{p.a + n * a.radius, p.b - n * b.radius, id}}}};
}

// Box vertex bits 0,1,2 select the positive X,Y,Z side respectively.
constexpr unsigned faces[6][4]{{0,4,6,2}, {1,3,7,5}, {0,1,5,4},
                               {2,6,7,3}, {0,2,3,1}, {4,5,7,6}};
constexpr ConvexHull::Edge edges[12]{{0,1}, {2,3}, {4,5}, {6,7}, {0,2}, {1,3},
                                     {4,6}, {5,7}, {0,4}, {1,5}, {2,6}, {3,7}};
struct Poly {
    const ConvexHull *hull;
    V p;
    R r;
    V half;
    const Facet *facet{};
    V front;

    explicit Poly(const Facet &f)
        : hull{}, facet(&f), front(glm::normalize(glm::cross(f.b - f.a, f.c - f.a))) {}
    bool box() const { return !hull && !facet; }
    V corner(unsigned i) const { return i == 0 ? facet->a : (i == 1 ? facet->b : facet->c); }

    Poly(const Shape &s, V position, const R &rotation)
        : hull(std::get_if<ConvexHull>(&s)), p(position), r(rotation) {
        if (!hull)
            half = std::get<Box>(s).half;
    }
    unsigned faceCount() const { return facet ? 2 : hull ? unsigned(hull->faces().size()) : 6; }
    V normal(unsigned i) const {
        if (facet)
            return i == 0 ? front : -front;
        return hull ? r * hull->normals()[i] : (i % 2 ? r[i/2] : -r[i/2]);
    }
    std::span<const unsigned> face(unsigned i) const {
        if (facet) {
            static constexpr unsigned winding[2][3]{{0,1,2},{0,2,1}};
            return winding[i];
        }
        if (hull)
            return hull->faces()[i];
        return faces[i];
    }
    V vertex(unsigned i) const {
        if (facet)
            return corner(i);
        if (hull)
            return p + r * hull->vertices()[i];
        return p + r * V(i & 1 ? half.x : -half.x, i & 2 ? half.y : -half.y, i & 4 ? half.z : -half.z);
    }
    float maximum(V n) const {
        if (facet)
            return std::max({glm::dot(n,facet->a),glm::dot(n,facet->b),glm::dot(n,facet->c)});
        const V d = glm::transpose(r) * n;
        float projection;
        if (hull) {
            projection = -infinity;
            for (const auto v : hull->vertices())
                projection = std::max(projection, glm::dot(d, v));
        } else {
            projection = glm::dot(glm::abs(d), half);
        }
        return glm::dot(n, p) + projection;
    }
    float plane(unsigned i) const {
        return !box() ? glm::dot(vertex(face(i).front()), normal(i)) : glm::dot(p, normal(i)) + half[i/2];
    }
    unsigned edgeCount() const { return facet ? 3 : hull ? unsigned(hull->edges().size()) : 12; }
    Segment edge(unsigned i) const {
        if (facet)
            return {corner(i),corner((i+1)%3)};
        const auto e = hull ? hull->edges()[i] : edges[i];
        return {vertex(e.a), vertex(e.b)};
    }
    unsigned directionCount() const { return hull ? edgeCount() : 3; }
    V direction(unsigned i) const {
        if (facet)
            return glm::normalize(corner((i+1)%3)-corner(i));
        if (!hull)
            return r[i];
        const auto e = hull->edges()[i];
        return glm::normalize(r * (hull->vertices()[e.b] - hull->vertices()[e.a]));
    }
    unsigned supportEdge(unsigned directionIndex, V n) const {
        if (facet)
            return directionIndex;
        const V d = glm::transpose(r) * n;
        if (!hull) {
            const unsigned axis0 = directionIndex == 0 ? 1 : 0;
            const unsigned axis1 = directionIndex == 2 ? 1 : 2;
            return directionIndex * 4 + (d[axis0] > 0 ? 1 : 0) + (d[axis1] > 0 ? 2 : 0);
        }
        const V along = direction(directionIndex);
        float best = -infinity;
        unsigned index = directionIndex;
        for (unsigned i = 0; i < edgeCount(); ++i) {
            if (squared(glm::cross(direction(i), along)) > parallel)
                continue;
            const float score = glm::dot(d, hull->vertices()[hull->edges()[i].a]);
            if (score > best) {
                index = i;
                best = score;
            }
        }
        return index;
    }
};

// For convex polygons the largest quadrilateral for a fixed diagonal chooses
// the farthest vertex independently on either side. Preserve cyclic order.
Patch reduce(V n, std::span<const Point> points) {
    Patch patch{n, 0, {}};
    if (points.size() <= 4) {
        for (const auto &p : points)
            patch.points[patch.count++] = p;
        return patch;
    }
    float largest = -1.f;
    const unsigned count = unsigned(points.size());
    for (unsigned i = 0; i + 3 < count; ++i) {
        for (unsigned j = i + 2; j + 1 < count; ++j) {
            const V axis = glm::cross(n, points[j].a - points[i].a);
            auto distance = [&](unsigned k) { return std::abs(glm::dot(axis, points[k].a - points[i].a)); };
            unsigned b = i + 1, d = j + 1;
            for (unsigned k = i + 2; k < j; ++k)
                if (distance(k) > distance(b)) b = k;
            for (unsigned k = j + 2; k < count; ++k)
                if (distance(k) > distance(d)) d = k;
            const float area = distance(b) + distance(d);
            if (area > largest) {
                largest = area;
                patch = {n, 4, {points[i], points[b], points[j], points[d]}};
            }
        }
    }
    return patch;
}

struct ClipVertex {
    V p;
    Id sides;
};
constexpr unsigned maxClip = 2 * ConvexHull::maxVertices;
Result clip(const Poly &a, unsigned ref, const Poly &b, float skin) {
    const V n = a.normal(ref);
    unsigned incident = 0;
    float best = infinity;
    for (unsigned i = 0; i < b.faceCount(); ++i) {
        const float projection = glm::dot(b.normal(i), n);
        if (projection < best) {
            best = projection;
            incident = i;
        }
    }
    const auto reference = a.face(ref), polygon = b.face(incident);
    ClipVertex scratch[2][maxClip];
    auto *in = scratch[0], *out = scratch[1];
    unsigned count = unsigned(polygon.size());
    for (unsigned i = 0; i < count; ++i)
        in[i] = {b.vertex(polygon[i]), (Id{1} << i) | (Id{1} << ((i + count - 1) % count))};
    V edgeStart = a.vertex(reference.back());
    for (unsigned j = 0; j < reference.size(); ++j) {
        const V end = a.vertex(reference[j]);
        const V axis = glm::cross(end - edgeStart, n);
        unsigned size = 0;
        auto from = in[count - 1];
        float u = glm::dot(axis, from.p - end);
        for (unsigned i = 0; i < count; ++i) {
            const auto to = in[i];
            const float v = glm::dot(axis, to.p - end);
            if ((u > 0 && v < 0) || (u < 0 && v > 0)) {
                out[size++] = {from.p + u / (u - v) * (to.p - from.p),
                               (from.sides & to.sides) | (Id{1} << (32 + j))};
            }
            if (v <= 0)
                out[size++] = to;
            from = to;
            u = v;
        }
        if (size == 0)
            return std::nullopt;
        std::swap(in, out);
        count = size;
        edgeStart = end;
    }
    Point points[maxClip];
    unsigned accepted = 0;
    for (unsigned i = 0; i < count; ++i) {
        const float gap = glm::dot(n, in[i].p - edgeStart);
        if (gap > skin)
            continue;
        const auto code = in[i].sides;
        const Id feature = (Id{1} << 40) | (Id{ref} << 24) | (Id{incident} << 16) |
                           (Id(std::countr_zero(code)) << 8) | Id(std::bit_width(code));
        points[accepted++] = {in[i].p - gap * n, in[i].p, feature};
    }
    if (!accepted)
        return std::nullopt;
    return reduce(n, {points, accepted});
}
Result alignedBoxes(const Poly &a, const Poly &b, float skin) {
    const V d = glm::transpose(a.r) * (b.p - a.p);
    const V gap = glm::abs(d) - (a.half + b.half);
    const int k = gap.x > gap.y ? (gap.x > gap.z ? 0 : 2) : (gap.y > gap.z ? 1 : 2);
    if (gap[k] > skin)
        return std::nullopt;
    const V lo = glm::max(-a.half, d - b.half);
    const V hi = glm::min(a.half, d + b.half);
    const int u = (k + 1) % 3, v = (k + 2) % 3;
    if (lo[u] > hi[u] || lo[v] > hi[v])
        return std::nullopt;
    const float sign = d[k] < 0 ? -1.f : 1.f;
    const V n = sign * a.r[k];
    Patch patch{n, 0, {}};
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned corner = i ^ (i >> 1);
        if (((corner & 1) && lo[u] == hi[u]) || ((corner & 2) && lo[v] == hi[v]))
            continue;
        V p;
        p[k] = sign * a.half[k];
        p[u] = (corner & 1) ? hi[u] : lo[u];
        p[v] = (corner & 2) ? hi[v] : lo[v];
        const V x = a.p + a.r * p;
        const Id id = (Id{2} << 40) | (unsigned(k) << 3) | (sign > 0 ? 4u : 0u) | corner;
        patch.points[patch.count++] = {x, x + n * gap[k], id};
    }
    return patch;
}

struct Axis {
    V normal;
    float separation;
    unsigned ref;
    bool fromB;
    std::optional<std::pair<unsigned, unsigned>> edge;
};

std::optional<Axis> polyAxis(const Poly &a, const Poly &b, float skin) {
    float gap = -infinity;
    unsigned ref = 0;
    bool fromB = false;
    auto testFaces = [&](const Poly &x, const Poly &y, bool flipped) {
        for (unsigned i = 0; i < x.faceCount(); ++i) {
            const float g = -y.maximum(-x.normal(i)) - x.plane(i);
            if (g > skin)
                return false;
            if (g > gap) {
                gap = g;
                ref = i;
                fromB = flipped;
            }
        }
        return true;
    };
    if (!testFaces(a, b, false) || !testFaces(b, a, true))
        return std::nullopt;
    // Prefer a face for effectively tied axes to preserve the support polygon.
    float edgeGap = gap + epsilon;
    unsigned edgeA = 0, edgeB = 0;
    std::optional<V> edgeNormal;
    for (unsigned i = 0; i < a.directionCount(); ++i) {
        const V d = a.direction(i);
        for (unsigned j = 0; j < b.directionCount(); ++j) {
            const V cross = glm::cross(d, b.direction(j));
            const float n2 = squared(cross);
            if (n2 <= parallel)
                continue;
            const V n = cross / std::sqrt(n2);
            const float forward = -b.maximum(-n) - a.maximum(n);
            const float reverse = -a.maximum(-n) - b.maximum(n);
            const float g = std::max(forward, reverse);
            if (g > skin)
                return std::nullopt;
            if (g > edgeGap) {
                edgeGap = g;
                edgeNormal = forward > reverse ? n : -n;
                edgeA = i;
                edgeB = j;
            }
        }
    }
    if (edgeNormal)
        return Axis{*edgeNormal,edgeGap,ref,fromB,std::pair{edgeA,edgeB}};
    return Axis{fromB ? -b.normal(ref) : a.normal(ref),gap,ref,fromB,std::nullopt};
}

Result polyPair(const Poly &a, const Poly &b, float skin) {
    if (a.box() && b.box() && a.r == b.r)
        return alignedBoxes(a, b, skin);
    const auto axis = polyAxis(a,b,skin);
    if (!axis)
        return std::nullopt;
    if (axis->edge) {
        const unsigned x = a.supportEdge(axis->edge->first,axis->normal);
        const unsigned y = b.supportEdge(axis->edge->second,-axis->normal);
        const auto pair = closest(a.edge(x), b.edge(y));
        return Patch{axis->normal, 1, {{{pair.a, pair.b, (Id{3} << 40) | (Id{x} << 16) | y}}}};
    }
    return axis->fromB ? reversed(clip(b, axis->ref, a, skin)) : clip(a, axis->ref, b, skin);
}

// The face candidate is the projection of the rounded core clipped to the
// reference polygon. Parallel capsules get support at both ends.
Result faceRound(const Poly &poly, unsigned ref, Round round, float skin) {
    const V n = poly.normal(ref);
    const auto [p, q] = round.core;
    const V d = q - p;
    float t0 = 0, t1 = 1;
    unsigned first = 0, last = 1;
    auto trim = [&](float u, float v, unsigned feature) {
        if (u > 0 && v > 0)
            return false;
        if (u > 0) {
            const float fraction = u / (u - v);
            if (fraction > t0) {
                t0 = fraction;
                first = feature;
            }
        } else if (v > 0) {
            const float fraction = u / (u - v);
            if (fraction < t1) {
                t1 = fraction;
                last = feature;
            }
        }
        return t0 <= t1;
    };
    if (poly.box()) {
        const auto u = glm::transpose(poly.r) * (p - poly.p);
        const auto v = glm::transpose(poly.r) * (q - poly.p);
        for (unsigned i = 0; i < 3; ++i)
            if (i != ref/2 && (!trim(u[i] - poly.half[i], v[i] - poly.half[i], 2 + 2*i) ||
                               !trim(-u[i] - poly.half[i], -v[i] - poly.half[i], 3 + 2*i)))
                return std::nullopt;
    } else {
        const auto face = poly.face(ref);
        V start = poly.vertex(face.back());
        for (unsigned j = 0; j < face.size(); ++j) {
            const V end = poly.vertex(face[j]);
            const V side = glm::cross(end - start, n);
            if (!trim(glm::dot(p - end, side), glm::dot(q - end, side), j + 2))
                return std::nullopt;
            start = end;
        }
    }
    const float offset = poly.plane(ref);
    Patch patch{n, 0, {}};
    auto add = [&](V center, unsigned code) {
        const float gap = glm::dot(n, center) - offset - round.radius;
        if (gap <= skin) {
            const V b = center - n * round.radius;
            patch.points[patch.count++] = {b - gap * n, b, (Id{4} << 40) | (Id{ref} << 16) | code};
        }
    };
    add(p + t0 * d, first);
    if (squared((t1 - t0) * d) > epsilon * epsilon)
        add(p + t1 * d, last);
    if (!patch.count)
        return std::nullopt;
    return patch;
}

Result polyRound(const Poly &poly, Round round, float skin) {
    const auto [p, q] = round.core;
    unsigned ref = 0;
    float gap = -infinity;
    for (unsigned i = 0; i < poly.faceCount(); ++i) {
        const V n = poly.normal(i);
        const float g = std::min(glm::dot(p, n), glm::dot(q, n)) - poly.plane(i) - round.radius;
        if (g > skin)
            return std::nullopt;
        if (g > gap) {
            gap = g;
            ref = i;
        }
    }
    auto face = faceRound(poly, ref, round, skin);
    if (face) {
        for (unsigned i = 0; i < face->count; ++i) {
            const auto &point = face->points[i];
            if (glm::dot(point.b - point.a, face->normal) <= gap + epsilon)
                return face;
        }
    }

    // A face not containing the support point leaves two distinct cases.
    // Outside, the minimum distance lies at an endpoint projected onto a
    // face or on one of the polyhedron edges. Inside, use penetration SAT.
    const V segment = q - p;
    const auto intersectsCore = [&] {
        if (poly.facet) {
            // A triangle has no volume. If the core crosses its plane
            // outside the finite face the nearest edge still supplies the gap.
            const float d0 = glm::dot(poly.front,p - poly.facet->a);
            const float d1 = glm::dot(poly.front,q - poly.facet->a);
            if (!face)
                return false;
            if (d0 == d1)
                return d0 == 0;
            const float t = d0/(d0-d1);
            if (t < 0 || t > 1)
                return false;
            const auto x = p + t*segment;
            for (unsigned i = 0; i != 3; ++i) {
                const auto edge = poly.edge(i);
                if (glm::dot(glm::cross(edge.b - edge.a, x - edge.a),poly.front) < 0)
                    return false;
            }
            return true;
        }
        float enter = 0, leave = 1;
        for (unsigned i = 0; i < poly.faceCount(); ++i) {
            const V n = poly.normal(i);
            const float offset = poly.plane(i);
            const float u = glm::dot(n, p) - offset, v = glm::dot(n, q) - offset;
            if (u > 0 && v > 0)
                return false;
            if (u > 0)
                enter = std::max(enter, u / (u - v));
            else if (v > 0)
                leave = std::min(leave, u / (u - v));
        }
        return enter <= leave;
    };
    if (!intersectsCore()) {
        float best = infinity;
        Result nearest;
        for (unsigned i = 0; i < poly.faceCount(); ++i) {
            const V n = poly.normal(i);
            const float plane = poly.plane(i);
            const float u = glm::dot(n,p) - plane, v = glm::dot(n,q) - plane;
            if ((u >= 0 && u < best) || (v >= 0 && v < best)) {
                auto projected = faceRound(poly, i, round, skin);
                if (!projected)
                    continue;
                for (unsigned j = 0; j < projected->count; ++j) {
                    const auto &pt = projected->points[j];
                    if ((pt.feature & 0xffff) > 1)
                        continue;
                    const float d = glm::dot(pt.b - pt.a, n) + round.radius;
                    if (d >= 0.f && d < best) {
                        best = d;
                        nearest = projected;
                    }
                }
            }
        }
        for (unsigned i = 0; i < poly.edgeCount(); ++i) {
            const auto point = closest(poly.edge(i), round.core);
            const V delta = point.b - point.a;
            const float distance = glm::length(delta);
            if (distance < best && distance > 0) {
                const V n = delta / distance;
                best = distance;
                nearest = Patch{n, 1, {{{point.a, point.b - round.radius * n, (Id{5} << 40) | i}}}};
            }
        }
        if (best > round.radius + skin)
            return std::nullopt;
        return nearest;
    }

    // An embedded ball has no segment edge axes. The closest supporting
    // plane determines the escape normal even at a rounded polygon boundary.
    if (p == q) {
        const V n = poly.normal(ref);
        const V projected = p + (poly.plane(ref) - glm::dot(n,p)) * n;
        auto polygon = poly.face(ref);
        V boundary = poly.vertex(polygon.front());
        float distance2 = squared(projected-boundary);
        unsigned edge = 0;
        for (unsigned i = 0; i < polygon.size(); ++i) {
            const V a = poly.vertex(polygon[i]);
            const V d = poly.vertex(polygon[(i+1)%polygon.size()]) - a;
            const V v = a + d * std::clamp(glm::dot(projected-a,d)/squared(d),0.f,1.f);
            const float d2 = squared(projected-v);
            if (d2 < distance2) {
                boundary = v;
                distance2 = d2;
                edge = i;
            }
        }
        return Patch{n,1,{{{boundary,p-n*round.radius,(Id{6}<<40)|(Id{ref}<<16)|edge}}}};
    }
    float bestGap = -infinity;
    unsigned direction = 0;
    std::optional<V> axis;
    for (unsigned i = 0; i < poly.directionCount(); ++i) {
        const V cross = glm::cross(segment, poly.direction(i));
        const float n2 = squared(cross);
        if (n2 <= parallel * squared(segment))
            continue;
        const V n = cross / std::sqrt(n2);
        const float forward = glm::dot(p, n) - poly.maximum(n) - round.radius;
        const float reverse = -glm::dot(p, n) - poly.maximum(-n) - round.radius;
        if (std::max(forward, reverse) > bestGap) {
            bestGap = std::max(forward, reverse);
            direction = i;
            axis = forward > reverse ? n : -n;
        }
    }
    if (face && gap + epsilon >= bestGap)
        return face;
    if (!axis)
        throw std::domain_error("no separating axis for embedded rounded shape");
    const unsigned edge = poly.supportEdge(direction, *axis);
    const auto point = closest(poly.edge(edge), round.core);
    return Patch{*axis, 1, {{{point.a, point.b - round.radius * *axis, (Id{5} << 40) | edge}}}};
}

Result translated(Result patch, V offset) {
    if (patch)
        for (unsigned i = 0; i < patch->count; ++i) {
            patch->points[i].a += offset;
            patch->points[i].b += offset;
        }
    return patch;
}
} // namespace

Result collide(const Shape &a, V posA, R rotA, const Shape &b, V posB, R rotB, float skin) {
    const bool roundA = std::holds_alternative<Ball>(a) || std::holds_alternative<Capsule>(a);
    const bool roundB = std::holds_alternative<Ball>(b) || std::holds_alternative<Capsule>(b);
    if (roundA && roundB)
        return roundPair(rounded(a, posA, rotA), rounded(b, posB, rotB), skin);
    if (roundB)
        return translated(polyRound(Poly(a, V(0), rotA), rounded(b, posB - posA, rotB), skin), posA);
    if (roundA)
        return translated(reversed(polyRound(Poly(b, V(0), rotB), rounded(a, posA - posB, rotA), skin)), posB);
    return polyPair(Poly(a, posA, rotA), Poly(b, posB, rotB), skin);
}

std::optional<Patch> collideFacet(const Shape &s, V center, R rotation, const Facet &f, float skin) {
    // Subtract the dynamic centre before fitting a facet plane or clipping.
    // Both windings are real support faces of a zero-thickness triangle.
    const Facet relative{f.a-center,f.b-center,f.c-center};
    const Poly triangle(relative);
    if (std::holds_alternative<Ball>(s) || std::holds_alternative<Capsule>(s))
        return translated(reversed(polyRound(triangle,rounded(s,V(0),rotation),skin)),center);
    return translated(reversed(polyPair(triangle, Poly(s,V(0),rotation),skin)),center);
}
namespace continuous_detail {
namespace {
bool roundShape(const Shape &s) {
    return std::holds_alternative<Ball>(s) || std::holds_alternative<Capsule>(s);
}
Gap polyGap(const Poly &a, const Poly &b) {
    const auto axis = polyAxis(a,b,infinity).value();
    return {axis.normal,axis.separation};
}
Gap roundedGap(const Poly &poly, Round core) {
    const auto patch = polyRound(poly,core,infinity).value();
    float distance = infinity;
    for (unsigned i=0; i<patch.count; ++i) {
        auto &p = patch.points[i];
        distance = std::min(distance,glm::dot(p.b-p.a,patch.normal));
    }
    return {patch.normal,distance};
}
} // namespace

Gap separation(const MovingShape &a, const MovingShape &b) {
    const bool ra = roundShape(a.shape), rb = roundShape(b.shape);
    if (ra && rb) {
        const auto x = rounded(a.shape,{},a.rotation);
        const auto y = rounded(b.shape,b.center-a.center,b.rotation);
        const auto p = closest(x.core,y.core);
        const V d = p.b - p.a;
        const float len = glm::length(d);
        // Coincident cores overlap: advancement only needs their signed gap.
        if (len == 0)
            return {d,-x.radius-y.radius};
        return {d/len,len-x.radius-y.radius};
    }
    if (ra) {
        const auto gap = roundedGap(Poly(b.shape,{},b.rotation),
                                    rounded(a.shape,a.center-b.center,a.rotation));
        return {-gap.axis,gap.distance};
    }
    if (rb)
        return roundedGap(Poly(a.shape,{},a.rotation),rounded(b.shape,b.center-a.center,b.rotation));
    return polyGap(Poly(a.shape,{},a.rotation),Poly(b.shape,b.center-a.center,b.rotation));
}
Gap separation(const MovingShape &a,const Facet &b) {
    const Facet relative{b.a-a.center,b.b-a.center,b.c-a.center};
    const Poly triangle(relative);
    if (roundShape(a.shape)) {
        const auto gap = roundedGap(triangle,rounded(a.shape,{},a.rotation));
        return {-gap.axis,gap.distance};
    }
    return polyGap(Poly(a.shape,{},a.rotation),triangle);
}
} // namespace continuous_detail
} // namespace omg::physics::rigid
