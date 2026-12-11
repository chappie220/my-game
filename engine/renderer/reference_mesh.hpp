#pragma once

#include <cmath>
#include <cstdint>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <numbers>
#include <vector>

namespace omg {
struct Vertex {
    glm::vec3 position, normal, albedo;
    glm::vec2 metalRough, uv;
};
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

// A common surface and identical sphere geometry isolate material differences.
inline Mesh referenceMesh() {
    Mesh mesh;
    for (glm::vec2 corner : {glm::vec2{-7, -6}, {7, -6}, {7, 6}, {-7, 6}})
        mesh.vertices.push_back(
            {{corner.x, 0, corner.y}, {0, 1, 0}, {.24f, .31f, .34f}, {0, .78f}, corner * .7f});
    mesh.indices = {0, 2, 1, 0, 3, 2};
    const glm::vec3 colors[] = {{.85f, .30f, .11f}, {.045f, .34f, .31f}, {.63f, .67f, .74f}};
    const glm::vec2 materials[] = {{.72f, .28f}, {.02f, .42f}, {.90f, .21f}};
    constexpr unsigned rings = 32, slices = 64;
    constexpr float pi = std::numbers::pi_v<float>;
    for (unsigned object = 0; object < 3; ++object) {
        const auto start = static_cast<std::uint32_t>(mesh.vertices.size());
        for (unsigned i = 0; i <= rings; ++i) {
            const float v = static_cast<float>(i) / rings;
            for (unsigned j = 0; j <= slices; ++j) {
                const float u = static_cast<float>(j) / slices;
                glm::vec3 normal{std::sin(pi * v) * std::cos(2 * pi * u), std::cos(pi * v),
                                 std::sin(pi * v) * std::sin(2 * pi * u)};
                glm::vec3 center{(static_cast<float>(object) - 1) * 1.68f, .72f, 0};
                mesh.vertices.push_back(
                    {center + .72f * normal, normal, colors[object], materials[object], {u, v}});
            }
        }
        for (unsigned i = 0; i < rings; ++i) {
            for (unsigned j = 0; j < slices; ++j) {
                auto a = start + i * (slices + 1) + j, b = a + slices + 1;
                if (i != 0)
                    mesh.indices.insert(mesh.indices.end(), {a, a + 1, b});
                if (i + 1 != rings)
                    mesh.indices.insert(mesh.indices.end(), {a + 1, b + 1, b});
            }
        }
    }
    return mesh;
}
} // namespace omg
