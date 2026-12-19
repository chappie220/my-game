#pragma once

#include "engine/physics/rigid_world.hpp"
#include <compare>

namespace omg::physics::rigid {
struct ChunkKey {
    std::uint64_t world, object;
    std::uint32_t face, level, x, y, stitch;
    auto operator<=>(const ChunkKey &) const = default;
};
using FeatureId = std::uint64_t;
struct WorldTriangle {
    glm::dvec3 a, b, c;
    FeatureId feature;
};
struct WorldRay {
    glm::dvec3 origin, direction;
    double maxDistance;
};
struct Hit {
    BodyId object;
    FeatureId feature;
    double distance;
    glm::dvec3 point, normal;
};

// Child bounds in metres relative to this node's local centre.
// A zero count references another Node4; otherwise first indexes the leaf array.
struct Node4 {
    glm::dvec3 center;
    glm::vec4 lo[3], hi[3];
    std::uint32_t first[4], count[4], size;
};
struct Triangle {
    glm::dvec3 a, ab, ac; // chunk-local; preserve shared edge precision
    FeatureId feature;
};
struct CookedChunk {
    ChunkKey key;
    std::uint64_t geometryRevision;
    LocalFrame frame;
    glm::dvec3 lo, hi; // closed world bounds
    std::vector<Node4> nodes;
    std::vector<Triangle> leaves;
};

std::shared_ptr<const CookedChunk> cook(ChunkKey key, std::uint64_t revision, LocalFrame frame,
                                        std::span<const WorldTriangle> triangles);
// Internal traversal: caller validates the ray and normalizes direction once.
std::optional<Hit> raycastChunk(const CookedChunk &, const WorldRay &, bool simd = true);
std::optional<Hit> sweepChunk(const CookedChunk &, const WorldRay &, double radius);
void visit(const CookedChunk &, glm::dvec3 lo, glm::dvec3 hi, void *context,
           void (*callback)(void *, const WorldTriangle &), bool simd = true);
} // namespace omg::physics::rigid
