#pragma once
#include "engine/planet/types.hpp"
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace omg::planet {
inline glm::dvec3 unitDirection(glm::dvec3 p) {
    const auto length = std::hypot(p.x, p.y, p.z);
    if (!(length > 0 && std::isfinite(length)))
        throw std::invalid_argument("invalid planet direction");
    return p / length;
}
inline glm::dvec3 geographic(double latitude, double longitude) {
    if (!(std::abs(latitude) <= std::numbers::pi / 2 && std::isfinite(longitude)))
        throw std::invalid_argument("invalid latitude or longitude");
    const auto c = std::abs(latitude) == std::numbers::pi / 2 ? 0. : std::cos(latitude);
    return {c * std::cos(longitude), std::sin(latitude), -c * std::sin(longitude)};
}
inline glm::dvec2 angles(glm::dvec3 p) {
    const auto n = unitDirection(p);
    const auto h = std::hypot(n.x, n.z);
    return {std::atan2(n.y, h), h > 0 ? std::atan2(-n.z, n.x) : 0.};
}
inline double arcDistance(glm::dvec3 a, glm::dvec3 b, double radius) {
    if (!(radius > 0 && std::isfinite(radius)))
        throw std::invalid_argument("invalid planet radius");
    a = unitDirection(a);
    b = unitDirection(b);
    return radius * std::atan2(glm::length(glm::cross(a, b)), glm::dot(a, b));
}
inline glm::vec3 relativeFloat(glm::dvec3 point, glm::dvec3 origin) {
    const auto p = point - origin;
    for (unsigned i = 0; i < 3; ++i)
        if (!(std::abs(p[i]) <= std::numeric_limits<float>::max()))
            throw std::out_of_range("GPU range");
    return glm::vec3(p);
}
struct PlanetFrame {
    glm::dvec3 center{};
    glm::dvec3 global(glm::dvec3 local) const { return center + local; }
    glm::dvec3 planet(glm::dvec3 globalPoint) const { return globalPoint - center; }
};
struct Tangent {
    glm::dvec3 origin;
    glm::dmat3 axes;
    static Tangent at(glm::dvec3 p) {
        const auto up = unitDirection(p);
        const auto east = std::hypot(up.x, up.z) < 1.e-12
                              ? glm::dvec3{0, 0, -1}
                              : unitDirection(glm::cross(glm::dvec3{0, 1, 0}, up));
        const auto north = unitDirection(glm::cross(up, east));
        return {p, {glm::cross(north, up), north, up}};
    }
    glm::dvec3 local(glm::dvec3 p) const { return glm::transpose(axes) * (p - origin); }
    glm::dvec3 planet(glm::dvec3 offset) const { return origin + axes * offset; }
};
} // namespace omg::planet
