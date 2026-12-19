#include "engine/physics/continuous.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <glm/gtc/quaternion.hpp>
#include <limits>

namespace omg::physics::rigid {
namespace {
using V = glm::vec3;
using M = glm::mat3;
using continuous_detail::separation;

// Operate about the first COM to resolve micron gaps without subtracting
// rounded absolute positions at the end of each conservative advancement.
struct MotionPath {
    const MovingShape &body;
    V origin;
    float omega, angularSpeedBound;

    MotionPath(const MovingShape &input, V anchor)
        : body(input), origin(input.center - anchor - input.offset), omega(glm::length(input.spin)),
          angularSpeedBound(0) {
        if (omega > 0) {
            // Round cross sections are rotation invariant. Only motion of
            // their cores contributes to the angular closing speed.
            if (std::holds_alternative<Ball>(input.shape)) {
                angularSpeedBound = glm::length(glm::cross(input.spin, input.offset));
            } else if (const auto *rod = std::get_if<Capsule>(&input.shape)) {
                const V axis = rod->halfLength * input.rotation[2];
                angularSpeedBound = std::max(glm::length(glm::cross(input.spin, input.offset + axis)),
                                             glm::length(glm::cross(input.spin, input.offset - axis)));
            } else {
                const Bounds box = bounds(input.shape, input.rotation);
                const V far = glm::max(glm::abs(input.offset + box.lo), glm::abs(input.offset + box.hi));
                angularSpeedBound = omega * glm::length(far);
            }
        }
    }
    MovingShape at(float t) const {
        MovingShape sample = body;
        if (omega > 0 && t > 0) {
            const M turn = glm::mat3_cast(glm::angleAxis(omega * t, body.spin / omega));
            sample.rotation = turn * body.rotation;
            sample.offset = turn * body.offset;
        }
        sample.center = origin + t * body.velocity + sample.offset;
        return sample;
    }
    V pointVelocity(V p, float t) const {
        return body.velocity + glm::cross(body.spin, p - (origin + t * body.velocity));
    }
};
struct WallPath {
    Facet triangle;
    static constexpr float angularSpeedBound = 0;
    const Facet &at(float) const { return triangle; }
    V pointVelocity(V, float) const { return V(0); }
};
std::optional<Patch> contact(const MovingShape &a, const Facet &b, float band) {
    return collideFacet(a.shape, a.center, a.rotation, b, band);
}
std::optional<Patch> contact(const MovingShape &a, const MovingShape &b, float band) {
    return collide(a.shape, a.center, a.rotation, b.shape, b.center, b.rotation, band);
}

template <class PathB>
std::optional<Impact> advance(const MotionPath &a, const PathB &b, V relativeVelocity, V anchor,
                              float duration) {
    assert(duration >= 0 && std::isfinite(duration));
    constexpr float tolerance = 2.e-6f;
    float t = 0;
    for (unsigned iteration = 0; iteration < 64; ++iteration) {
        const auto x = a.at(t);
        const auto &y = b.at(t);
        const auto [axis, gap] = separation(x, y);
        if (gap <= tolerance) {
            if (t == 0 && gap < -tolerance)
                return std::nullopt;
            // A nearby shared edge can enter the tolerance band before its
            // neighbour's supporting face. Resolve any representable positive
            // distance before sorting the two impact times.
            if (gap > 0.f && t < duration) {
                const float bound = glm::dot(relativeVelocity, axis) + a.angularSpeedBound + b.angularSpeedBound;
                if (bound > 0.f && t + gap / bound > t) {
                    t = std::min(duration,t+gap/bound);
                    continue;
                }
            }

            // Reconstruct the actual features. Face-on contact applies the
            // resultant at the centroid, avoiding a fictitious corner torque.
            const auto patch = contact(x, y, 2 * tolerance);
            if (!patch)
                throw SweepExhausted{};
            float fastest = -std::numeric_limits<float>::infinity();
            V pa(0), pb(0);
            unsigned count = 0;
            for (unsigned i = 0; i < patch->count; ++i) {
                const auto &p = patch->points[i];
                const float approach =
                    glm::dot(patch->normal, a.pointVelocity(p.a, t) - b.pointVelocity(p.b, t));
                if (approach > fastest + tolerance) {
                    fastest = approach;
                    pa = pb = V(0);
                    count = 0;
                }
                if (approach >= fastest - tolerance) {
                    pa += p.a;
                    pb += p.b;
                    ++count;
                }
            }
            if (fastest <= 0)
                return std::nullopt;
            return Impact{t, patch->normal, anchor + pa / float(count), anchor + pb / float(count)};
        }

        // A fixed separating plane cannot close faster than the COM speed
        // along its normal plus both maximum angular point speeds.
        const float closing = glm::dot(relativeVelocity, axis) + a.angularSpeedBound + b.angularSpeedBound;
        if (closing <= 0 || gap > closing * (duration - t) + tolerance)
            return std::nullopt;
        const float next = std::min(duration, t + gap / closing);
        if (next <= t)
            throw SweepExhausted{};
        t = next;
    }
    throw SweepExhausted{};
}
} // namespace

std::optional<Impact> sweep(const MovingShape &a, const MovingShape &b, float duration) {
    return advance(MotionPath(a, a.center), MotionPath(b, a.center), a.velocity - b.velocity, a.center,
                   duration);
}

std::optional<Impact> sweep(const MovingShape &a, const Facet &b, float duration) {
    const WallPath wall{{b.a - a.center, b.b - a.center, b.c - a.center}};
    return advance(MotionPath(a, a.center), wall, a.velocity, a.center, duration);
}
} // namespace omg::physics::rigid
