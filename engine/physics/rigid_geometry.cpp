#include "engine/physics/rigid_geometry.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace omg::physics::rigid {
namespace {
using D = glm::dvec3;
using M = glm::dmat3;
M diagonal(D d) {
    return M{d.x, 0., 0., 0., d.y, 0., 0., 0., d.z};
}

MassProperties checked(double mass, D center, M inertia) {
    const glm::mat3 tensor(inertia);
    const float det = glm::determinant(tensor);
    if (!(mass > 0. && mass <= std::numeric_limits<float>::max() && det > 0.f && std::isfinite(det)))
        throw std::invalid_argument("mass or inertia outside solver range");
    return {float(mass), glm::vec3(center), tensor};
}

constexpr double pi = std::numbers::pi;
MassProperties properties(Ball ball) {
    const double r = ball.radius;
    if (!(r > 0.))
        throw std::invalid_argument("non-positive ball radius");
    const double m = (4. / 3.) * pi * r * r * r;
    return checked(m, D(0), M(.4 * m * r * r));
}
MassProperties properties(Box box) {
    const D h(box.half);
    if (!(h.x > 0 && h.y > 0 && h.z > 0))
        throw std::invalid_argument("non-positive box extent");
    const double m = 8. * h.x * h.y * h.z;
    const D s = h * h;
    return checked(m, D(0), diagonal((m / 3.) * D(s.y + s.z, s.x + s.z, s.x + s.y)));
}
MassProperties properties(Capsule capsule) {
    const double r = capsule.radius, h = capsule.halfLength;
    if (!(r > 0. && h > 0.))
        throw std::invalid_argument("non-positive capsule dimensions");
    const double cylinder = 2. * pi * r * r * h;
    const double caps = (4. / 3.) * pi * r * r * r;
    // Each hemisphere's centroid lies 3r/8 beyond its equator.
    const double axial = (.5 * cylinder + .4 * caps) * r * r;
    const double radial = cylinder * (.25 * r * r + h * h / 3.) +
                          caps * (.4 * r * r + h * h + .75 * h * r);
    return checked(cylinder + caps, D(0), diagonal({radial, radial, axial}));
}
MassProperties properties(const ConvexHull &hull) {
    return hull.massProperties();
}

Bounds rotated(Ball ball, const glm::mat3 &) {
    return {glm::vec3(-ball.radius), glm::vec3(ball.radius)};
}
Bounds rotated(Box box, const glm::mat3 &r) {
    const auto h = glm::abs(r[0]) * box.half.x + glm::abs(r[1]) * box.half.y +
                   glm::abs(r[2]) * box.half.z;
    return {-h, h};
}
Bounds rotated(Capsule capsule, const glm::mat3 &r) {
    const auto h = glm::abs(r[2]) * capsule.halfLength + capsule.radius;
    return {-h, h};
}
Bounds rotated(const ConvexHull &hull, const glm::mat3 &r) {
    const auto vertices = hull.vertices();
    auto lo = r * vertices.front(), hi = lo;
    for (const auto v : vertices.subspan(1)) {
        const auto p = r * v;
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    return {lo, hi};
}
} // namespace

ConvexHull::ConvexHull(std::vector<glm::vec3> vertices, std::vector<Face> faces)
    : vertices_(std::move(vertices)), faces_(std::move(faces)) {
    const auto n = vertices_.size();
    if (n < 4 || n > maxVertices || faces_.size() < 4 || faces_.size() > 2 * n - 4)
        throw std::invalid_argument("invalid convex hull size");
    D origin(0);
    for (const D p : vertices_) {
        if (!std::isfinite(glm::dot(p, p)))
            throw std::invalid_argument("non-finite hull vertex");
        origin += p;
    }
    origin /= double(n);
    double scale = 0;
    for (const D p : vertices_)
        scale = std::max(scale, glm::length(p - origin));
    const double tolerance = 1.e-6 * scale;
    bool directed[maxVertices][maxVertices]{};
    bool used[maxVertices]{};
    double volume = 0.;
    D first(0);
    M second(0);
    for (const auto &face : faces_) {
        if (face.size() < 3 || face.size() >= n)
            throw std::invalid_argument("invalid hull polygon size");
        bool onFace[maxVertices]{};
        for (const auto i : face) {
            if (i >= n || onFace[i])
                throw std::invalid_argument("invalid hull polygon index");
            used[i] = onFace[i] = true;
        }
        const D a = vertices_[face[0]];
        const D axis = glm::cross(D(vertices_[face[1]]) - a, D(vertices_[face[2]]) - a);
        if (!(glm::length(axis) > tolerance * tolerance))
            throw std::invalid_argument("degenerate hull polygon");
        const D normal = glm::normalize(axis);
        for (unsigned i = 0; i < n; ++i) {
            const double side = glm::dot(normal, D(vertices_[i]) - a);
            if (onFace[i] ? std::abs(side) > tolerance : side >= -tolerance)
                throw std::invalid_argument("expected outward convex hull with merged coplanar faces");
        }
        normals_.emplace_back(normal);
        for (unsigned k = 0; k < face.size(); ++k) {
            const auto i = face[k], j = face[(k + 1) % face.size()];
            const D p = vertices_[i], edge = D(vertices_[j]) - p;
            const D inward = glm::cross(normal, edge);
            for (auto v : face)
                if (v != i && v != j && glm::dot(inward, D(vertices_[v]) - p) <= tolerance * glm::length(edge))
                    throw std::invalid_argument("non-convex hull polygon");
            if (directed[i][j])
                throw std::invalid_argument("repeated oriented edge");
            directed[i][j] = true;
            if (i < j)
                edges_.push_back({i, j});
        }
        // Integrate first and second moments over a fan of interior tetrahedra.
        for (unsigned k = 2; k < face.size(); ++k) {
            const D x = a - origin, y = D(vertices_[face[k - 1]]) - origin, z = D(vertices_[face[k]]) - origin;
            const double weight = glm::dot(x, glm::cross(y, z)) / 6.;
            const auto sum = x + y + z;
            volume += weight;
            first += weight * sum / 4.;
            second += weight / 20. * (glm::outerProduct(sum, sum) + glm::outerProduct(x, x) +
                                      glm::outerProduct(y, y) + glm::outerProduct(z, z));
        }
    }
    for (unsigned i = 0; i < n; ++i) {
        if (!used[i])
            throw std::invalid_argument("unused hull vertex");
        for (unsigned j = 0; j < i; ++j)
            if (directed[i][j] != directed[j][i])
                throw std::invalid_argument("open hull");
    }
    if (!(volume > 0.))
        throw std::invalid_argument("non-positive hull volume");
    const D center = first / volume;
    second -= volume * glm::outerProduct(center, center);
    const double trace = second[0][0] + second[1][1] + second[2][2];
    properties_ = checked(volume, origin + center, M(trace) - second);
}

MassProperties massProperties(const Shape &shape) {
    return std::visit([](const auto &s) { return properties(s); }, shape);
}
Bounds bounds(const Shape &shape, glm::mat3 rotation) {
    return std::visit([&](const auto &s) { return rotated(s, rotation); }, shape);
}
} // namespace omg::physics::rigid
