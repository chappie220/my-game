#pragma once
#include "engine/physics/rigid_geometry.hpp"

namespace omg::physics::rigid {
// Trusted shape and triangle data in a common local frame (metres, seconds).
struct MovingShape {
    const Shape &shape;
    glm::vec3 center;
    glm::mat3 rotation;
    glm::vec3 velocity, spin;
    glm::vec3 offset{}; // from body COM to shape origin, in frame axes at t=0
};
struct Facet {
    glm::vec3 a, b, c;
};
struct SweepExhausted {};
struct Impact {
    float time;
    glm::vec3 normal, a, b; // A toward B, points in frame axes
};

// Initial penetration is owned by discrete contact solving. A touching pair
// yields time zero only if approaching. No callback or heap allocation.
std::optional<Impact> sweep(const MovingShape &, const MovingShape &, float duration);
std::optional<Impact> sweep(const MovingShape &, const Facet &, float duration);
// Fixed orientation, displacement over [0,1]. The inflated skin belongs to
// the mover and touching it is blocking only in the closing direction.
using LinearCast = std::variant<std::monostate, Impact, SweepExhausted>;
// Includes spin and offsets. Accept closing contact within the skin band.
LinearCast sweepMotion(const MovingShape &, const MovingShape &, float duration, float skin);
LinearCast sweepLinear(const MovingShape &, const Facet &, float limit);
LinearCast sweepLinear(const MovingShape &, const MovingShape &stationary, float limit);
std::optional<Patch> collideFacet(const Shape &, glm::vec3 center, glm::mat3 rotation, const Facet &,
                                  float skin);
namespace continuous_detail {
struct Gap {
    glm::vec3 axis;
    float distance;
};
Gap separation(const MovingShape &, const MovingShape &);
Gap separation(const MovingShape &, const Facet &);
} // namespace continuous_detail
} // namespace omg::physics::rigid
