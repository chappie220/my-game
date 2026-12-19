#pragma once
#include "engine/physics/rigid_world.hpp"

namespace omg::physics::rigid::solver {
bool wideAvailable();
using V = glm::vec3;
using M = glm::mat3;
struct Basis {
    V u, v;
    Basis() = default;
    explicit Basis(V n) {
        const V axis = std::abs(n.x) < .8f ? V(1, 0, 0) : V(0, 1, 0);
        u = glm::normalize(glm::cross(n, axis));
        v = glm::cross(n, u);
    }
    V expand(glm::vec2 t) const { return u * t.x + v * t.y; }
    glm::vec2 project(V t) const { return {glm::dot(t, u), glm::dot(t, v)}; }
};
struct Response {
    float mass; // inverse mass of writable side
    M inertia;  // inverse inertia in solver frame
};
struct Arms {
    V ra, rb;
};
struct Row : Arms {
    V momentA, momentB;
    float diagonal, target, normal;
    float coupling, determinant;
    bool impact;
};
struct Block {
    std::uint32_t a, b;
    Response left, right;
    V normal;
    Basis basis;
    float stick, slide;
    unsigned count;
    std::size_t first;
    Arms center{};
    glm::mat2 tangentMass{};
    glm::vec2 friction{};
    float radius{}, twist{}, twistMass{};
};
struct Softness {
    float gamma, biasRate;
};
struct Solver {
    std::span<V> v, w;
    std::span<Row> rows;
    Softness soft;
    void prepare(Block &, std::span<const Contact>, float restitution);
    void warm(const Block &);
    enum class Change { unchanged, applied };
    Change solve(Block &);
    // Exactly four independent blocks from one color. No writable endpoint
    // may also appear as a read-only endpoint in another lane.
    Change solve4(Block *const *four);
    void save(const Block &, std::span<Contact>) const;

  private:
    Change solveFrom(Block &, unsigned first, Change);
    float normalSpeed(const Block &, const Row &) const;
    void push(const Block &, const Row &, float impulse);
    V relative(const Block &, const Arms &) const;
    void apply(const Block &, const Arms &, V impulse);
};
} // namespace omg::physics::rigid::solver
