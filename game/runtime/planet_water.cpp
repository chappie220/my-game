#include "game/runtime/planet_water.hpp"
#include "engine/terrain/hydrograph.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg::planet {
Terrain playableTerrain(const Definition &world, Patch patch) {
    return generateHydraulic(world, patch);
}

glm::dvec3 flightDatum(const Definition &world, glm::dvec3 support) {
    const auto radial = glm::normalize(support);
    if (const auto column = waterColumn(world, radial)) {
        const double radius = world.radius + column->elevation;
        if (radius > glm::length(support))
            return radial * radius;
    }
    return support;
}

physics::WaterResult waterAt(const Definition &world, const physics::rigid::StaticView &scene,
                             glm::dvec3 foot, glm::vec3 up, float height) {
    using D = glm::dvec3;
    const double radius = glm::length(foot);
    if (!(std::isfinite(radius) && radius > 0 && height > 0 && std::isfinite(height) &&
          std::abs(glm::length(up) - 1.f) < 1.e-5f))
        throw std::invalid_argument("invalid planetary water probe");
    const D axis = glm::normalize(D(up));
    if (scene.coverage({foot, foot + axis * double(height), 0}) == physics::Coverage::pending)
        return physics::Pending{};
    const D radial = foot / radius;
    const auto column = waterColumn(world, radial);
    if (!column)
        return physics::Dry{};
    const double surface = world.radius + column->elevation;
    if (radius >= surface)
        return physics::Dry{};
    // Project the free-surface intersection along the character's own up.
    const double incidence = glm::dot(axis, column->normal);
    if (!(incidence > 0.))
        throw std::invalid_argument("water probe points away from the surface");
    const double gap = surface - radius;
    const double c = gap * (surface + radius), b = glm::dot(foot, axis);
    const bool level = column->kind != WaterKind::river;
    const double depth = level ? c / (std::sqrt(b * b + c) + b)
                               : gap * glm::dot(radial, column->normal) / incidence;
    const D point = foot + depth * axis;
    const D normal = level ? glm::normalize(point) : column->normal;
    return physics::Submerged{column->id, point, glm::vec3(normal),
                              float(depth), std::min(1.f, float(depth) / height), column->current,
                              column->density};
}
} // namespace omg::planet
