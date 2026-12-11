#pragma once

#include "engine/renderer/mesh.hpp"
#include <numbers>

namespace omg {
inline Mesh triangleMesh() {
    Mesh mesh;
    mesh.vertices = {{{-1, -1, 0}, {0, 0, 1}}, {{1, -1, 0}, {0, 0, 1}}, {{0, 1, 0}, {0, 0, 1}}};
    mesh.indices = {0, 1, 2};
    mesh.finalize();
    return mesh;
}

inline void appendQuad(Mesh &mesh, glm::vec3 center, glm::vec3 u, glm::vec3 v, float repeats) {
    const auto start = static_cast<std::uint32_t>(mesh.vertices.size());
    for (glm::vec2 uv : {glm::vec2{0, 0}, {1, 0}, {1, 1}, {0, 1}}) {
        const auto p = center + (uv.x - .5f) * u + (uv.y - .5f) * v;
        mesh.vertices.push_back(
            {p, glm::normalize(glm::cross(u, v)), glm::vec3(1), {}, uv * repeats, {glm::normalize(u), 1}});
    }
    for (auto i : {0u, 1u, 2u, 0u, 2u, 3u})
        mesh.indices.push_back(start + i);
}

inline Mesh planeMesh() {
    Mesh mesh;
    appendQuad(mesh, {}, {32, 0, 0}, {0, 0, -32}, 32);
    mesh.finalize();
    return mesh;
}

inline Mesh cubeMesh() {
    Mesh mesh;
    for (int axis = 0; axis < 3; ++axis) {
        glm::vec3 n{}, u{};
        n[axis] = 1;
        u[(axis + 1) % 3] = 1;
        const auto v = glm::cross(n, u);
        appendQuad(mesh, .5f * n, u, v, 1);
        appendQuad(mesh, -.5f * n, -u, v, 1);
    }
    mesh.finalize();
    return mesh;
}

inline Mesh sphereMesh(unsigned rings = 48) {
    if (rings < 3 || rings > 256)
        throw std::invalid_argument("sphere rings");
    Mesh mesh;
    const unsigned slices = rings * 2;
    constexpr float pi = std::numbers::pi_v<float>;
    for (unsigned i = 0; i <= rings; ++i) {
        const float v = static_cast<float>(i) / rings;
        for (unsigned j = 0; j <= slices; ++j) {
            const float u = static_cast<float>(j) / slices;
            const float a = j == slices ? 0.f : 2 * pi * u;
            const float radius = i == rings ? 0.f : std::sin(pi * v);
            glm::vec3 n{radius * std::cos(a), std::cos(pi * v), radius * std::sin(a)};
            mesh.vertices.push_back({n, n, glm::vec3(1), {}, {u, v}, {-std::sin(a), 0, std::cos(a), 1}});
        }
    }
    for (unsigned i = 0; i < rings; ++i) {
        for (unsigned j = 0; j < slices; ++j) {
            auto a = i * (slices + 1) + j, b = a + slices + 1;
            if (i)
                mesh.indices.insert(mesh.indices.end(), {a, a + 1, b});
            if (i + 1 != rings)
                mesh.indices.insert(mesh.indices.end(), {a + 1, b + 1, b});
        }
    }
    mesh.finalize();
    return mesh;
}
} // namespace omg
