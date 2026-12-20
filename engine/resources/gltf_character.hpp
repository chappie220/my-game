#pragma once

#include "engine/animation/clip.hpp"
#include "engine/renderer/material.hpp"
#include "engine/renderer/mesh.hpp"
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace omg {
// A missing indices array means dense deltas in vertex order.
struct GltfDelta {
    std::vector<glm::vec3> values;
    std::vector<std::uint32_t> indices;
};
struct GltfMorph {
    GltfDelta positions, normals;
};
struct GltfPrimitive {
    std::string group;
    unsigned surfaceTag{};
    Material material;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<std::string> targetNames;
    std::vector<GltfMorph> targets;
    std::vector<glm::uvec4> joints;
    std::vector<glm::vec4> weights;
    std::vector<std::uint32_t> weld; // UV seam vertex -> shared normal accumulator
    unsigned jointCount{};
    bool hasNormals{}, hasTangents{};
};
struct GltfCharacter {
    animation::Library library;
    std::vector<GltfPrimitive> primitives;
    std::vector<glm::vec3> jointOrigins; // Global bind translations in skin joint order
    std::map<std::string, std::vector<glm::vec3>> jointMorphs;
};

// Triangle primitives in file coordinates. Character meshes share a bind space.
// Throws on malformed data, unsupported encodings or missing files.
GltfCharacter loadGltfCharacter(const std::filesystem::path& path);

// Bake the morphed bind frame and a separate, immutable weight stream.
// The palette covers the whole skeleton, including joints used by other parts.
Mesh bindGltf(const GltfPrimitive&, std::span<const float> morphWeights, unsigned jointCount);

// One weight per target. Supply composed joint * inverseBind matrices in
// JOINTS_0 order, or an empty span for the bind pose. Returns a finalized mesh.
Mesh evaluateGltf(const GltfPrimitive&, std::span<const float> morphWeights,
                  std::span<const glm::mat4> jointMatrices = {});
} // namespace omg
