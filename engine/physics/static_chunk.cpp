#include "engine/physics/static_chunk.hpp"
#include "engine/physics/wide.hpp"
#include "engine/physics/continuous.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace omg::physics::rigid {
namespace {
using D = glm::dvec3;
using Index = std::uint32_t;
constexpr double barycentricTolerance = 2.e-8; // shared with planet::raycast

struct Box3 {
    D lo, hi;
    void include(D p) {
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
};
Box3 range(std::span<const Triangle> triangles) {
    Box3 box{triangles.front().a, triangles.front().a};
    for (const auto &t : triangles) {
        box.include(t.a);
        box.include(t.a + t.ab);
        box.include(t.a + t.ac);
    }
    return box;
}

float outward(double value, float sign) {
    return std::nextafter(static_cast<float>(value), sign * std::numeric_limits<float>::infinity());
}

// Coarse tiles are partitioned into successively smaller local subtrees.
// Each node rebases before rounding bounds; the leaf retains exact double
// edges, including triangles that individually exceed the float budget.
Index split(CookedChunk &result, Index first, Index count, Box3 extent) {
    const auto index = static_cast<Index>(result.nodes.size());
    result.nodes.emplace_back();
    Node4 node{};
    node.center = (extent.lo + extent.hi) * .5;
    auto triangles = std::span(result.leaves).subspan(first, count);
    if (count > 4) {
        const D width = extent.hi - extent.lo;
        int axis = width.y > width.x ? 1 : 0;
        if (width.z > width[axis])
            axis = 2;
        const auto project = [axis](const Triangle &t) { return 3. * t.a[axis] + t.ab[axis] + t.ac[axis]; };
        std::ranges::sort(triangles, [&](const Triangle &a, const Triangle &b) {
            const double pa = project(a), pb = project(b);
            return pa != pb ? pa < pb : a.feature < b.feature;
        });
    }
    node.size = std::min(count, 4u);
    Index begin = 0;
    for (Index i = 0; i < node.size; ++i) {
        const auto end = Index(std::uint64_t(i + 1) * count / node.size);
        const auto length = end - begin;
        const auto box = range(triangles.subspan(begin, length));
        for (int k = 0; k < 3; ++k) {
            // The ray reference admits a small barycentric halo. Include it in
            // the broad phase as well, including on zero-width node axes.
            const double halo = 1.e-8 + 2. * barycentricTolerance * (box.hi[k] - box.lo[k]);
            node.lo[k][i] = outward((box.lo[k] - node.center[k]) - halo, -1);
            node.hi[k][i] = outward((box.hi[k] - node.center[k]) + halo, 1);
        }
        if (length == 1) {
            node.first[i] = first + begin;
            node.count[i] = 1;
        } else {
            node.first[i] = split(result, first + begin, length, box);
        }
        begin = end;
    }
    result.nodes[index] = node;
    return index;
}

bool finite(D point) { return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z); }

#ifdef OMG_PHYSICS_SSE2
// The slabs stay double precision even for a near-parallel ray with an
// origin many kilometres outside the node. One mask bit per child.
OMG_AVX2_FUNCTION unsigned ray4(const Node4 &node, D p, D direction, double limit, double *entry) {
    auto near = _mm256_set1_pd(-1.e-8), far = _mm256_set1_pd(limit);
    int mask = 15;
    for (int k = 0; k < 3; ++k) {
        const auto lo = _mm256_cvtps_pd(_mm_loadu_ps(&node.lo[k].x));
        const auto hi = _mm256_cvtps_pd(_mm_loadu_ps(&node.hi[k].x));
        const auto o = _mm256_set1_pd(p[k]);
        if (direction[k] == 0) {
            mask &= _mm256_movemask_pd(
                _mm256_and_pd(_mm256_cmp_pd(lo, o, _CMP_LE_OQ), _mm256_cmp_pd(o, hi, _CMP_LE_OQ)));
        } else {
            const auto d = _mm256_set1_pd(direction[k]);
            const auto a = _mm256_div_pd(_mm256_sub_pd(lo, o), d);
            const auto b = _mm256_div_pd(_mm256_sub_pd(hi, o), d);
            near = _mm256_max_pd(near, _mm256_min_pd(a, b));
            far = _mm256_min_pd(far, _mm256_max_pd(a, b));
        }
    }
    _mm256_storeu_pd(entry, near);
    return mask & _mm256_movemask_pd(_mm256_cmp_pd(near, far, _CMP_LE_OQ));
}

OMG_AVX2_FUNCTION unsigned box4(const Node4 &node, D lo, D hi) {
    int mask = 15;
    for (int k = 0; k < 3; ++k) {
        const auto a = _mm256_cvtps_pd(_mm_loadu_ps(&node.lo[k].x));
        const auto b = _mm256_cvtps_pd(_mm_loadu_ps(&node.hi[k].x));
        mask &= _mm256_movemask_pd(_mm256_and_pd(_mm256_cmp_pd(a, _mm256_set1_pd(hi[k]), _CMP_LE_OQ),
                                                 _mm256_cmp_pd(_mm256_set1_pd(lo[k]), b, _CMP_LE_OQ)));
    }
    return mask;
}

__m128d half(const glm::vec4 &values, int i) { return _mm_setr_pd(values[i], values[i + 1]); }

unsigned rayPairs(const Node4 &node, D p, D direction, double limit, double *entry) {
    unsigned bits = 0;
    for (int i = 0; i < 4; i += 2) {
        auto near = _mm_set1_pd(-1.e-8), far = _mm_set1_pd(limit);
        int mask = 3;
        for (int k = 0; k < 3; ++k) {
            const auto lo = half(node.lo[k], i), hi = half(node.hi[k], i);
            const auto o = _mm_set1_pd(p[k]);
            if (direction[k] == 0) {
                mask &= _mm_movemask_pd(_mm_and_pd(_mm_cmple_pd(lo, o), _mm_cmple_pd(o, hi)));
            } else {
                const auto d = _mm_set1_pd(direction[k]);
                const auto a = _mm_div_pd(_mm_sub_pd(lo, o), d);
                const auto b = _mm_div_pd(_mm_sub_pd(hi, o), d);
                near = _mm_max_pd(near, _mm_min_pd(a, b));
                far = _mm_min_pd(far, _mm_max_pd(a, b));
            }
        }
        _mm_storeu_pd(entry + i, near);
        bits |= (mask & _mm_movemask_pd(_mm_cmple_pd(near, far))) << i;
    }
    return bits;
}

unsigned boxPairs(const Node4 &node, D lo, D hi) {
    unsigned bits = 0;
    for (int i = 0; i < 4; i += 2) {
        int mask = 3;
        for (int k = 0; k < 3; ++k) {
            const auto a = _mm_cmple_pd(half(node.lo[k], i), _mm_set1_pd(hi[k]));
            const auto b = _mm_cmple_pd(_mm_set1_pd(lo[k]), half(node.hi[k], i));
            mask &= _mm_movemask_pd(_mm_and_pd(a, b));
        }
        bits |= mask << i;
    }
    return bits;
}
#endif

struct RayQuery {
    wide::Isa isa;
    const CookedChunk &chunk;
    const WorldRay &ray;
    D origin, direction;
    double limit;
    std::optional<Hit> hit;
    double radius{};

    void sphere(const Triangle &t) {
        // A query includes initial overlap, endpoint contact and grazing
        // contact. A sliding mover deliberately excludes these cases.
        const D a = t.a - origin, b = a + t.ab, c = a + t.ac;
        const D n = glm::normalize(glm::cross(t.ab, t.ac));
        const double plane = glm::dot(n, a), rate = glm::dot(n, direction);
        double entry = 0.;
        if (std::abs(plane) > radius) {
            if (plane * rate <= 0.)
                return;
            entry = (plane - std::copysign(radius, plane)) / rate;
            if (entry > limit)
                return;
        }

        auto accept = [&](double d, D point, D normal) {
            if (hit && d == limit && hit->feature <= t.feature)
                return;
            limit = d;
            hit = Hit{chunk.key.object, t.feature, d, ray.origin + chunk.frame.axes * point,
                      chunk.frame.axes * normal};
        };
        const D centre = entry * direction;
        const D onFace = centre + (plane - glm::dot(centre, n)) * n;
        if (glm::dot(glm::cross(t.ab, onFace - a), n) >= 0. &&
            glm::dot(glm::cross(c - b, onFace - b), n) >= 0. &&
            glm::dot(glm::cross(-t.ac, onFace - c), n) >= 0.) {
            accept(entry, onFace, plane > 0. || (plane == 0. && rate > 0.) ? -n : n);
            return;
        }

        // The plane entry missed the face. Use Ball CCD for the rounded
        // boundary. Rebase at the ray origin, never the world origin.
        using V = glm::vec3;
        const Facet facet{V(a), V(b), V(c)};
        const auto area = glm::length(glm::cross(facet.b - facet.a, facet.c - facet.a));
        if (area > 0 && std::isfinite(area) && float(radius) > 0 && std::isfinite(float(limit))) {
            const Shape ball = Ball{float(radius)};
            const MovingShape path{ball, {}, glm::mat3(1), V(limit * direction), {}};
            const auto cast = sweepLinear(path, facet, 1);
            if (const auto *impact = std::get_if<Impact>(&cast)) {
                const double d = limit * impact->time;
                // Only use the local solver inside its metric precision
                // budget. Near a tie, close the interval in doubles below.
                const double error = 2.e-6 + std::numeric_limits<float>::epsilon() *
                    (glm::length(a) + glm::length(b) + glm::length(c) + limit);
                const double closing = glm::dot(direction, D(impact->normal));
                if (closing * std::min({d, limit - d, 1.e-5}) > error) {
                    accept(d, D(impact->b), -D(impact->normal));
                    return;
                }
            }
        }

        // A tangent or exhausted cast cannot certify a miss. Resolve the
        // closed interval against each finite edge and its starting vertex.
        auto first = [&](D p, D velocity) -> std::optional<double> {
            const double speed2 = glm::dot(velocity, velocity);
            if (glm::dot(p, p) <= radius * radius)
                return 0.;
            if (speed2 == 0.)
                return {};
            const double closest = glm::dot(p, velocity) / speed2;
            const D miss = p - closest * velocity;
            const double chord2 = radius * radius - glm::dot(miss, miss);
            if (closest < 0 || chord2 < 0.)
                return {};
            return std::max(0., closest - std::sqrt(chord2 / speed2));
        };
        auto rim = [&](D start, D edge) {
            auto contact = [&](double d, D point) {
                const D delta = d * direction - point;
                const double length = glm::length(delta);
                accept(d, point, length > 0. ? delta / length : n);
            };
            if (const auto d = first(start, direction); d && *d <= limit)
                contact(*d, start);
            const D axis = glm::normalize(edge);
            const D p = start - axis * glm::dot(start, axis);
            const D v = direction - axis * glm::dot(direction, axis);
            if (const auto d = first(p, v); d && *d <= limit) {
                const double along = glm::dot(*d * direction - start, axis);
                if (along >= 0. && along <= glm::length(edge))
                    contact(*d, start + axis * along);
            }
        };
        rim(a, t.ab);
        rim(b, t.ac - t.ab);
        rim(c, -t.ac);
    }

    void test(const Triangle &t) {
        if (radius > 0.)
            return sphere(t);
        const D h = glm::cross(direction, t.ac);
        const double det = glm::dot(t.ab, h);
        if (std::abs(det) <= 1.e-14 * glm::length(t.ab) * glm::length(t.ac))
            return;
        const D delta = origin - t.a;
        const double u = glm::dot(delta, h) / det;
        if (u < -barycentricTolerance || u > 1. + barycentricTolerance)
            return;
        const D q = glm::cross(delta, t.ab);
        const double v = glm::dot(direction, q) / det;
        if (v < -barycentricTolerance || u + v > 1. + barycentricTolerance)
            return;
        const double d = glm::dot(t.ac, q) / det;
        if (d < -1.e-8 || d > limit)
            return;
        const double distance = std::max(0., d);
        if (hit && distance == limit && hit->feature <= t.feature)
            return;
        limit = distance;
        hit = Hit{chunk.key.object, t.feature, distance, ray.origin + ray.direction * distance,
                  chunk.frame.axes * glm::normalize(glm::cross(t.ab, t.ac))};
    }

    std::optional<double> entry(const Node4 &node, unsigned i, D p) const {
        double near = -1.e-8, far = limit;
        for (int k = 0; k < 3; ++k) {
            const double lo = node.lo[k][i] - radius, hi = node.hi[k][i] + radius;
            if (direction[k] == 0.) {
                if (p[k] < lo || p[k] > hi)
                    return std::nullopt;
            } else {
                const double a = (lo - p[k]) / direction[k], b = (hi - p[k]) / direction[k];
                near = std::max(near, std::min(a, b));
                far = std::min(far, std::max(a, b));
                if (near > far)
                    return std::nullopt;
            }
        }
        return near;
    }

    unsigned childrenMask(const Node4 &node, D p, double *entries) const {
#ifdef OMG_PHYSICS_SSE2
        if (isa == wide::Isa::avx2)
            return ray4(node, p, direction, limit, entries);
        if (isa == wide::Isa::sse2)
            return rayPairs(node, p, direction, limit, entries);
#endif
        unsigned bits = 0;
        for (Index i = 0; i < node.size; ++i)
            if (const auto near = entry(node, i, p)) {
                bits |= 1u << i;
                entries[i] = *near;
            }
        return bits;
    }

    void traverse(Index index) {
        const auto &node = chunk.nodes[index];
        const D p = origin - node.center;
        struct Child {
            double near;
            Index i;
        };
        double entries[4];
        const auto mask = childrenMask(node, p, entries);
        Child children[4];
        unsigned count = 0;
        for (Index i = 0; i < node.size; ++i) {
            if (mask & (1u << i)) {
                unsigned j = count++;
                while (j && children[j - 1].near > entries[i]) {
                    children[j] = children[j - 1];
                    --j;
                }
                children[j] = {entries[i], i};
            }
        }
        for (unsigned j = 0; j < count && children[j].near <= limit; ++j) {
            const auto i = children[j].i;
            if (node.count[i])
                test(chunk.leaves[node.first[i]]);
            else
                traverse(node.first[i]);
        }
    }
};

struct OverlapQuery {
    wide::Isa isa;
    const CookedChunk &chunk;
    Box3 local;
    void *context;
    void (*callback)(void *, const WorldTriangle &);

    unsigned childrenMask(const Node4 &node, D lo, D hi) const {
#ifdef OMG_PHYSICS_SSE2
        if (isa == wide::Isa::avx2)
            return box4(node, lo, hi);
        if (isa == wide::Isa::sse2)
            return boxPairs(node, lo, hi);
#endif
        unsigned bits = 0;
        for (Index i = 0; i < node.size; ++i)
            if (hi.x >= node.lo[0][i] && lo.x <= node.hi[0][i] && hi.y >= node.lo[1][i] &&
                lo.y <= node.hi[1][i] && hi.z >= node.lo[2][i] && lo.z <= node.hi[2][i])
                bits |= 1u << i;
        return bits;
    }

    void traverse(Index index) const {
        const auto &node = chunk.nodes[index];
        const auto mask = childrenMask(node, local.lo - node.center, local.hi - node.center);
        for (Index i = 0; i < node.size; ++i) {
            if (!(mask & (1u << i)))
                continue;
            if (node.count[i]) {
                const auto &t = chunk.leaves[node.first[i]];
                const auto &f = chunk.frame;
                const D a = f.origin + f.axes * t.a;
                callback(context, WorldTriangle{a, a + f.axes * t.ab, a + f.axes * t.ac, t.feature});
            } else {
                traverse(node.first[i]);
            }
        }
    }
};
} // namespace

std::shared_ptr<const CookedChunk> cook(ChunkKey key, std::uint64_t revision, LocalFrame frame,
                                        std::span<const WorldTriangle> triangles) {
    if (triangles.empty() || triangles.size() > std::numeric_limits<Index>::max())
        throw std::invalid_argument("invalid static triangle count");
    const auto local = glm::transpose(frame.axes);
    const auto metric = local * frame.axes;
    if (!finite(frame.origin) || !(glm::determinant(frame.axes) > 0))
        throw std::invalid_argument("invalid collision chunk frame");
    for (int i = 0; i < 3; ++i)
        if (!(glm::length(metric[i] - glm::dmat3(1.)[i]) < 1.e-9))
            throw std::invalid_argument("non-orthogonal collision chunk axes");

    auto result = std::make_shared<CookedChunk>();
    result->key = key;
    result->geometryRevision = revision;
    result->frame = frame;
    result->leaves.reserve(triangles.size());
    std::vector<FeatureId> features;
    features.reserve(triangles.size());
    Box3 world{triangles.front().a, triangles.front().a};
    for (const auto &t : triangles) {
        const D a = local * (t.a - frame.origin), ab = local * (t.b - t.a), ac = local * (t.c - t.a);
        const double area = glm::length(glm::cross(ab, ac));
        if (!finite(a) || !std::isfinite(area) || !(area > 1.e-14 * glm::length(ab) * glm::length(ac)))
            throw std::invalid_argument("non-finite or degenerate static triangle");
        world.include(t.a);
        world.include(t.b);
        world.include(t.c);
        features.push_back(t.feature);
        result->leaves.push_back({a, ab, ac, t.feature});
    }
    std::ranges::sort(features);
    if (std::ranges::adjacent_find(features) != features.end())
        throw std::invalid_argument("duplicate chunk feature");

    result->lo = world.lo;
    result->hi = world.hi;
    const auto extent = range(result->leaves);
    if (glm::any(glm::greaterThanEqual(extent.hi - extent.lo, D(std::numeric_limits<float>::max()))))
        throw std::out_of_range("static BVH width exceeds float range");
    split(*result, 0, Index(triangles.size()), extent);
    return result;
}

std::optional<Hit> raycastChunk(const CookedChunk &chunk, const WorldRay &ray, bool simd) {
    const auto local = glm::transpose(chunk.frame.axes);
    RayQuery query{simd ? wide::available() : wide::Isa::scalar,
                   chunk,
                   ray,
                   local * (ray.origin - chunk.frame.origin),
                   local * ray.direction,
                   ray.maxDistance,
                   {}};
    query.traverse(0);
    return query.hit;
}

std::optional<Hit> sweepChunk(const CookedChunk &chunk, const WorldRay &ray, double radius) {
    const auto local = glm::transpose(chunk.frame.axes);
    RayQuery query{wide::Isa::scalar, chunk, ray, local * (ray.origin - chunk.frame.origin),
                   local * ray.direction, ray.maxDistance, {}, radius};
    query.traverse(0);
    return query.hit;
}

void visit(const CookedChunk &chunk, D lo, D hi, void *context,
           void (*callback)(void *, const WorldTriangle &), bool simd) {
    const auto local = glm::transpose(chunk.frame.axes);
    const D half = .5 * (hi - lo);
    const D center = local * ((lo - chunk.frame.origin) + half);
    const D radius =
        glm::abs(local[0]) * half.x + glm::abs(local[1]) * half.y + glm::abs(local[2]) * half.z;
    OverlapQuery{simd ? wide::available() : wide::Isa::scalar,
                 chunk,
                 {center - radius, center + radius},
                 context,
                 callback}
        .traverse(0);
}
} // namespace omg::physics::rigid
