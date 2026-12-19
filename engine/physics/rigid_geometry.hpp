#pragma once

#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace omg::physics::rigid {
struct Ball {
    float radius;
};
struct Box {
    glm::vec3 half;
};
struct Capsule {
    float radius, halfLength; // segment along local Z, hemispheres excluded
};
struct MassProperties {
    float mass; // unit density
    glm::vec3 center;
    glm::mat3 inertia; // about center, in shape axes
};
class ConvexHull {
  public:
    static constexpr unsigned maxVertices = 32;
    using Face = std::vector<unsigned>;
    struct Edge {
        unsigned a, b;
    };
    // Closed, outward-wound, convex polygon faces. Construct once outside step().
    ConvexHull(std::vector<glm::vec3> vertices, std::vector<Face> faces);
    std::span<const glm::vec3> vertices() const { return vertices_; }
    std::span<const Face> faces() const { return faces_; }
    std::span<const glm::vec3> normals() const { return normals_; }
    std::span<const Edge> edges() const { return edges_; }
    MassProperties massProperties() const { return properties_; }

  private:
    std::vector<glm::vec3> vertices_;
    std::vector<Face> faces_;
    std::vector<glm::vec3> normals_;
    std::vector<Edge> edges_;
    MassProperties properties_;
};
using Shape = std::variant<Ball, Box, Capsule, ConvexHull>;
struct Bounds {
    glm::vec3 lo, hi;
};
struct Point {
    glm::vec3 a, b;
    std::uint64_t feature;
};
struct Patch {
    glm::vec3 normal; // A toward B, dot(b - a, normal) is signed separation
    unsigned count;
    std::array<Point, 4> points;
};

// Validate primitive dimensions at construction. All step queries use trusted shapes.
MassProperties massProperties(const Shape &);
Bounds bounds(const Shape &, glm::mat3 rotation);
std::optional<Patch> collide(const Shape &, glm::vec3 posA, glm::mat3 rotA,
                             const Shape &, glm::vec3 posB, glm::mat3 rotB, float skin);
} // namespace omg::physics::rigid
