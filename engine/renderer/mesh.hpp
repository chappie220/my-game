#pragma once
#include "engine/renderer/visibility.hpp"
#include <cmath>
#include <glm/ext/vector_uint4_sized.hpp>
#include <limits>
#include <stdexcept>
#include <vector>

namespace omg {
struct Vertex {
    glm::vec3 position, normal, albedo{1.f};
    glm::vec2 metalRough{0, .5f}, uv{};
    glm::vec4 tangent{1, 0, 0, 1};
};
// Optional vertex binding 2. Ordinary geometry keeps its 68-byte stride.
struct SkinVertex {
    glm::u16vec4 joints;
    glm::vec4 weights;
};
static_assert(sizeof(Vertex) == 68 && sizeof(SkinVertex) == 24 && offsetof(SkinVertex, weights) == 8);

struct Subset {
    std::uint32_t first, count, materialSlot{};
};

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<Subset> subsets;
    Bounds bounds{};
    std::vector<SkinVertex> skin;
    std::uint32_t jointCount{};

    // Finalize CPU data once before publishing the immutable snapshot.
    void finalize() {
        if (vertices.empty() || indices.empty() || indices.size() % 3 ||
            indices.size() > std::numeric_limits<std::uint32_t>::max())
            throw std::invalid_argument("invalid triangle mesh dimensions");
        if (skin.empty() != (jointCount == 0) || (!skin.empty() && skin.size() != vertices.size()) ||
            jointCount > 65536)
            throw std::invalid_argument("invalid skin dimensions");
        for (const auto &[joints, weights] : skin) {
            if (glm::any(glm::greaterThanEqual(glm::uvec4(joints), glm::uvec4(jointCount))))
                throw std::out_of_range("skin joint index");
            if (glm::any(glm::lessThan(weights, glm::vec4(0))) ||
                !(std::abs(glm::dot(weights, glm::vec4(1)) - 1.f) <= 1.e-5f))
                throw std::invalid_argument("invalid skin weights");
        }
        for (auto index : indices)
            if (index >= vertices.size())
                throw std::out_of_range("vertex index");
        if (subsets.empty())
            subsets.push_back({0, static_cast<std::uint32_t>(indices.size())});
        for (auto part : subsets)
            if (!part.count || part.count % 3 || part.first > indices.size() ||
                part.count > indices.size() - part.first)
                throw std::out_of_range("mesh subset");
        bounds = {vertices.front().position, vertices.front().position};
        for (const auto &v : vertices) {
            const auto b = glm::cross(v.normal, glm::vec3(v.tangent));
            const float length = glm::length(b);
            if (!(length > 1.e-6f && std::isfinite(length)) || std::abs(v.tangent.w) != 1.f ||
                !std::isfinite(glm::length(v.position)) || !std::isfinite(glm::length(v.uv)) ||
                !std::isfinite(glm::length(v.albedo)))
                throw std::invalid_argument("invalid vertex");
            bounds.minimum = glm::min(bounds.minimum, v.position);
            bounds.maximum = glm::max(bounds.maximum, v.position);
        }
    }
};
} // namespace omg
