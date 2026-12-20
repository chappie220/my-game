#pragma once
#include <cmath>
#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include <stdexcept>
#include <variant>

namespace omg::physics {
struct Dry {};
struct Submerged {
    std::uint64_t waterId;
    glm::dvec3 surface;
    glm::vec3 normal;
    float depth, immersion; // metres along up, fraction of body height
    glm::vec3 flow;
    float density;
};
struct Pending {};
using WaterResult = std::variant<Dry, Submerged, Pending>;
using WaterQuery = std::function<WaterResult(glm::dvec3, glm::vec3, std::uint64_t)>;

// Validate each external response once, before any solver consumes it.
inline WaterResult queryWater(const WaterQuery &query, glm::dvec3 p, glm::vec3 up, std::uint64_t tick) {
    auto result = query(p, up, tick);
    if (auto *w = std::get_if<Submerged>(&result)) {
        if (!w->waterId || !std::isfinite(glm::length(w->surface)) ||
            !std::isfinite(glm::length(w->flow)) || !(std::abs(glm::length(w->normal) - 1) < 1.e-4f) ||
            !(glm::dot(w->normal, up) > 0 && w->depth >= 0 && std::isfinite(w->depth) &&
              w->immersion >= 0 && w->immersion <= 1 && w->density > 0 && std::isfinite(w->density)))
            throw std::invalid_argument("invalid submerged sample");
    }
    return result;
}
} // namespace omg::physics
