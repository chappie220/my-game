#include "engine/physics/static_chunk.hpp"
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

bool finite(D point) {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

struct RayQuery {
    const CookedChunk &chunk;
    const WorldRay &ray;
    D origin, direction;
    double limit;
    std::optional<Hit> hit;

    void test(const Triangle &t) {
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
            const double lo = node.lo[k][i], hi = node.hi[k][i];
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

    void traverse(Index index) {
        const auto &node = chunk.nodes[index];
        const D p = origin - node.center;
        struct Child {
            double near;
            Index i;
        };
        Child children[4];
        unsigned count = 0;
        for (Index i = 0; i < node.size; ++i) {
            if (const auto near = entry(node, i, p)) {
                unsigned j = count++;
                while (j && children[j - 1].near > *near) {
                    children[j] = children[j - 1];
                    --j;
                }
                children[j] = {*near, i};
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
    const CookedChunk &chunk;
    Box3 local;
    void *context;
    void (*callback)(void *, const WorldTriangle &);

    void traverse(Index index) const {
        const auto &node = chunk.nodes[index];
        const D lo = local.lo - node.center, hi = local.hi - node.center;
        for (Index i = 0; i < node.size; ++i) {
            if (hi.x < node.lo[0][i] || lo.x > node.hi[0][i] || hi.y < node.lo[1][i] ||
                lo.y > node.hi[1][i] || hi.z < node.lo[2][i] || lo.z > node.hi[2][i])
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

std::optional<Hit> raycastChunk(const CookedChunk &chunk, const WorldRay &ray) {
    const auto local = glm::transpose(chunk.frame.axes);
    RayQuery query{chunk,           ray, local * (ray.origin - chunk.frame.origin), local * ray.direction,
                   ray.maxDistance, {}};
    query.traverse(0);
    return query.hit;
}

void visit(const CookedChunk &chunk, D lo, D hi, void *context,
           void (*callback)(void *, const WorldTriangle &)) {
    const auto local = glm::transpose(chunk.frame.axes);
    const D half = .5 * (hi - lo);
    const D center = local * ((lo - chunk.frame.origin) + half);
    const D radius = glm::abs(local[0]) * half.x + glm::abs(local[1]) * half.y + glm::abs(local[2]) * half.z;
    OverlapQuery{chunk, {center - radius, center + radius}, context, callback}.traverse(0);
}
} // namespace omg::physics::rigid
