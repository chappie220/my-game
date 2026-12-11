#include "engine/terrain/collision.hpp"
#include <cmath>

namespace omg::planet {
std::optional<Hit> raycast(const Terrain &terrain, glm::dvec3 origin, glm::dvec3 ray, double maxDistance) {
    const double len = glm::length(ray);
    if (!std::isfinite(glm::length(origin)) || !(len > 0 && std::isfinite(len)) ||
        !(maxDistance >= 0 && std::isfinite(maxDistance)))
        throw std::invalid_argument("invalid terrain ray");
    ray /= len;
    std::optional<Hit> hit;
    const auto &points = terrain.collision;
    const auto &indices = terrain.mesh.indices;
    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        const auto a = points.at(indices[i]);
        const auto e = points.at(indices[i + 1]) - a;
        const auto f = points.at(indices[i + 2]) - a;
        const auto h = glm::cross(ray, f);
        const double det = glm::dot(e, h);
        if (std::abs(det) <= 1.e-14 * glm::length(e) * glm::length(f))
            continue;
        const auto offset = origin - a;
        const double u = glm::dot(offset, h) / det;
        // Inclusive edges avoid losing a radial query to roundoff on both tiles.
        constexpr double epsilon = 2.e-8;
        if (u < -epsilon || u > 1. + epsilon)
            continue;
        const auto q = glm::cross(offset, e);
        const double v = glm::dot(ray, q) / det;
        if (v < -epsilon || u + v > 1. + epsilon)
            continue;
        const double t = glm::dot(f, q) / det;
        if (t < -1.e-8 || t > maxDistance)
            continue;
        maxDistance = std::max(0., t);
        hit = Hit{origin + maxDistance * ray, glm::normalize(glm::cross(e, f)), maxDistance};
    }
    return hit;
}

std::optional<Hit> ground(const Definition &world, const Terrain &terrain, glm::dvec3 direction) {
    world.validate();
    const auto up = glm::normalize(direction);
    return raycast(terrain, up * (world.radius + 30000.), -up, world.radius + 30000.);
}
} // namespace omg::planet
