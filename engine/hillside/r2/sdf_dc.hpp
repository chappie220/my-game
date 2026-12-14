#pragma once
#include <array>
#include <compare>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace omg::sdf {
inline constexpr int cells = 32, points = 33;
struct Vec {
    double x{}, y{}, z{};
    double &operator[](int i) { return i == 0 ? x : i == 1 ? y : z; }
    double operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
};
Vec operator+(Vec, Vec);
Vec operator-(Vec, Vec);
Vec operator*(Vec, double);
Vec operator/(Vec, double);
double dot(Vec, Vec);
Vec cross(Vec, Vec);
Vec unit(Vec);
struct Key {
    std::int64_t x{}, y{}, z{};
    std::int64_t &operator[](int i) { return i == 0 ? x : i == 1 ? y : z; }
    std::int64_t operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
    auto operator<=>(const Key &) const = default;
};
struct Rotation {
    // Right-handed orthonormal matrix, specified by columns.
    std::array<Vec, 3> column{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    static Rotation around_z(double radians);
    Vec to_local(Vec) const;
    Vec to_world(Vec) const;
};
enum class Operation { SHARP_SUBTRACT, SMOOTH_UNION };
struct Obb {
    Vec center;
    Rotation rotation;
    Vec half_extents;
    Operation operation;
    double k{};
};
struct Sample {
    double distance{};
    std::uint32_t source_id{}; // 0 = terrain; OBB i uses i+1; in a blend this is dominant branch.
    bool mixed{};              // True if its derivative combines multiple branches.
};
struct Hermite {
    Vec p, n;
    bool sharp{}; // Only true for an independently verified cutting-plane hit.
};
class Field {
  public:
    // Callbacks must be deterministic on world position and safe at ghost samples and +/- gradient step.
    Field(std::function<double(Vec)> terrain, std::vector<Obb> operations = {});
    // Architectural CSG: stable foundations-first evaluation. IDs refer to
    // original input slots. The constructor above retains explicit CSG order.
    static Field architecture(std::function<double(Vec)> terrain, std::vector<Obb> operations = {});
    Sample sample(Vec p) const;
    // Recover an analytic cut plane inside the final bracket when present.
    bool sharp_hit(Vec candidate, Vec a, Vec b, Hermite &out) const;
    Vec gradient(Vec p, double step) const; // Normalized outward gradient of final field.
  private:
    struct Evaluation {
        Sample s;
        Vec g;
    };
    Evaluation evaluate(Vec, double step, bool gradients) const;
    std::function<double(Vec)> terrain_;
    std::vector<Obb> ops_;
    std::vector<std::uint32_t> sequence_;
};
struct Grid {
    Vec origin{};
    double voxel{1};
    Vec world(Key) const;
};

Vec solve_qef(std::span<const Hermite>, Vec lo, Vec hi);

struct Vertex {
    Key cell;
    Vec p;
    std::uint8_t sheet{};
};
struct Triangle {
    std::array<std::uint32_t, 3> v;
};
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<Triangle> faces;
    std::size_t quads{};
    std::size_t degenerate_faces{};
};
// Chunk keys are chunk indices, not lattice positions. Same LOD, field and grid required across calls.
Mesh extract(const Field &, Grid, std::span<const Key> chunks);
struct Shading {
    std::vector<Vec> normals;
    std::vector<Triangle> indices; // Per triangle per corner, indexes normals independently of positions.
};
Shading normals_45(const Mesh &);
} // namespace omg::sdf
