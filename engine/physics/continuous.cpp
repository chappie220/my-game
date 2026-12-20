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

constexpr float tolerance = 2.e-6f;
constexpr float roundoff = 8 * std::numeric_limits<float>::epsilon();

// On a fixed separating normal n, every rotating support point has
// h'' = (n x omega) . (omega x arm). Bound the second factor by its
// invariant length. A sphere/capsule only rotates its core, not its radius.
struct Projection {
    struct Sample {
        float height, speed, curvature;
    };
    Sample samples[ConvexHull::maxVertices];
    unsigned count{};
    float peak = -std::numeric_limits<float>::infinity();

    Projection(const MovingShape &s, V n) {
        const float rate = glm::length(glm::cross(n, s.spin));
        auto add = [&](V local, float radius = 0) {
            const V r = s.rotation * local;
            const V angular = glm::cross(s.spin, r + s.offset);
            const float height = glm::dot(n, r) + radius;
            samples[count++] = {height, glm::dot(n, angular), rate * glm::length(angular)};
            peak = std::max(peak, height);
        };
        if (const auto *ball = std::get_if<Ball>(&s.shape)) {
            add({}, ball->radius);
        } else if (const auto *rod = std::get_if<Capsule>(&s.shape)) {
            add({0, 0, rod->halfLength}, rod->radius);
            add({0, 0, -rod->halfLength}, rod->radius);
        } else if (const auto *box = std::get_if<Box>(&s.shape)) {
            const auto h = box->half;
            for (unsigned k = 0; k < 8; ++k)
                add({k & 1 ? h.x : -h.x, k & 2 ? h.y : -h.y, k & 4 ? h.z : -h.z});
        } else {
            for (auto v : std::get<ConvexHull>(s.shape).vertices())
                add(v);
        }
    }
    // All triangle vertices are stationary. Only the highest is relevant.
    Projection(const Facet &f, V n) {
        peak = std::max({glm::dot(n, f.a), glm::dot(n, f.b), glm::dot(n, f.c)});
        samples[count++] = {peak, 0, 0};
    }
};

// A departing contact does not prove that a spinning body stays clear.
// Stop at the first positive root of any pair's quadratic support bound.
// Give an exactly tangent point a fraction of the geometric tolerance to
// distinguish curvature-driven approach from a rounded zero-speed root.
template <class B> float departureTime(const MovingShape &x, const B &y, V n, V translation, float gap) {
    const Projection a(x, n), b(y, -n);
    const float approach = glm::dot(n, translation);
    float step = std::numeric_limits<float>::infinity();
    for (const auto &p : std::span(a.samples).first(a.count)) {
        for (const auto &q : std::span(b.samples).first(b.count)) {
            const float distance = std::max(gap, tolerance * .5f) + (a.peak - p.height) + (b.peak - q.height);
            const float v = approach + p.speed + q.speed;
            const float acceleration = p.curvature + q.curvature;
            if (acceleration == 0 && v <= 0)
                continue;
            const float root = std::sqrt(v * v + 2 * acceleration * distance);
            const float dt = v > 0 ? 2 * distance / (v + root) : (root - v) / acceleration;
            step = std::min(step, dt);
        }
    }
    return step;
}

// A distant corner of a rotating platform can cross a fixed separating
// plane long before it could reach the ball. Bound separation against
// that same plane in the platform's rotating frame instead.
bool separatingBall(const MovingShape &platform, const MovingShape &ball, V n, float duration) {
    if (!std::holds_alternative<Ball>(ball.shape) || ball.offset != V(0))
        return false;
    const V d = ball.center - (platform.center-platform.offset);
    const V v = ball.velocity-platform.velocity;
    const V dn = glm::cross(platform.spin,n);
    const float speed = glm::dot(n,v) + glm::dot(dn,d);
    const float curvature = glm::length(dn) *
        (glm::length(platform.spin)*(glm::length(d)+duration*glm::length(v)) + 2*glm::length(v));
    return speed >= curvature*duration;
}

// A small crate resting off centre on a long rotating deck shares only
// part of its supporting face. A world-fixed plane bounds the wrong corner
// of the deck in that case. Instead co-rotate the separating plane with A.
// The signed distance of each corner of B is bounded below by a concave
// quadratic, so its minimum on the interval occurs at one of the endpoints.
bool separatingBox(const MovingShape &a, const MovingShape &b, V n, float duration, float residual) {
    if (!std::holds_alternative<Box>(b.shape))
        return false;
    const V h = std::get<Box>(b.shape).half;
    const V d = (b.center - b.offset) - (a.center - a.offset);
    const V v = b.velocity - a.velocity;
    const V dn = glm::cross(a.spin, n);
    const float speed = glm::dot(n, v) + glm::dot(dn, d);
    const float curvature =
        glm::length(dn) *
        (glm::length(a.spin) * (glm::length(d) + duration * glm::length(v)) + 2 * glm::length(v));
    const V relative = b.spin - a.spin;
    const float rotation = glm::length(relative) * (glm::length(a.spin) + glm::length(b.spin));
    const V local = glm::transpose(b.rotation) * n;
    const float extent = glm::dot(glm::abs(local), h);
    for (unsigned i = 0; i < 8; ++i) {
        const V vertex{i & 1 ? h.x : -h.x, i & 2 ? h.y : -h.y, i & 4 ? h.z : -h.z};
        const V arm = b.offset + b.rotation * vertex;
        const float gap = extent + glm::dot(local, vertex);
        const float rate = speed + glm::dot(n, glm::cross(relative, arm));
        const float bend = curvature + rotation * glm::length(arm);
        if (gap + duration * (rate - .5f * duration * bend) < -residual)
            return false;
    }
    return true;
}

template <bool skinCast = false, class PathB>
auto advance(const MotionPath &a, const PathB &b, V relativeVelocity, V anchor,
             float duration, float skin = 0) -> std::conditional_t<skinCast, LinearCast, std::optional<Impact>> {
    auto failure = []() -> std::conditional_t<skinCast, LinearCast, std::optional<Impact>> {
        if constexpr (skinCast)
            return SweepExhausted{};
        else
            throw SweepExhausted{};
    };
    assert(duration >= 0 && std::isfinite(duration));
    const float angular = a.angularSpeedBound + b.angularSpeedBound;
    // Bound residual normal travel by float precision over a local metre
    // plus the motion span, never accepting more than the separation band.
    const float residual =
        std::min(tolerance, roundoff * (1.f + duration * (glm::length(relativeVelocity) + angular)));
    float t = 0;
    for (unsigned iteration = 0; iteration < 64; ++iteration) {
        const auto x = a.at(t);
        const auto &y = b.at(t);
        const auto [axis, gap] = separation(x, y);
        if (gap <= tolerance) {
            // A rigid pair has a discrete solver for initial overlap. A
            // published body can already be inside the character's skin
            // before its sweep, so a closing pair must still report t=0.
            if (!skinCast && t == 0 && gap < -tolerance && angular == 0)
                return {};
            // Reconstruct the actual features. Face-on contact applies the
            // resultant at the centroid, avoiding a fictitious corner torque.
            const auto patch = contact(x, y, 2 * tolerance);
            if (!patch)
                return failure();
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
            if (fastest <= 0 || (t == 0 && fastest * duration <= residual)) {
                if (angular == 0 || t == duration)
                    return {};
                if constexpr (std::is_same_v<PathB,MotionPath>) {
                    if (separatingBall(x,y,axis,duration-t) || separatingBall(y,x,-axis,duration-t))
                        return {};
                    if constexpr (!skinCast) {
                        if (separatingBox(x, y, axis, duration - t, residual) ||
                            separatingBox(y, x, -axis, duration - t, residual))
                            return {};
                    }
                }
                // A departing contact may rotate back towards the capsule.
                // Spend at most a quarter of its inflated shell on this
                // bound instead of advancing one rounding unit at a time.
                const float dt = departureTime(x, y, axis, relativeVelocity, gap + .25f * skin);
                if (dt > duration - t)
                    return {};
                if (t + dt <= t)
                    return failure();
                t += dt;
                continue;
            }
            if (!skinCast && t == 0 && gap < -tolerance)
                return {}; // closing initial penetration belongs to the discrete solver
            // A nearby shared edge can enter the tolerance band before its
            // neighbour's supporting face. Resolve any representable positive
            // distance before sorting the two impact times.
            if (!skinCast && gap > 0.f && t < duration) {
                const float bound = glm::dot(relativeVelocity, axis) + angular;
                if (bound > 0.f && t + gap / bound > t) {
                    t = std::min(duration, t + gap / bound);
                    continue;
                }
            }

            return Impact{t, patch->normal, anchor + pa / float(count), anchor + pb / float(count)};
        }

        // For near-tangent published motion the absolute angular bound can
        // dwarf the closing speed. Bound the rotating supports on this
        // separating axis instead, including their curvature.
        if constexpr (skinCast) {
            if (angular > 0) {
                const float dt = departureTime(x, y, axis, relativeVelocity, gap);
                if (dt > duration - t)
                    return {};
                if (t + dt <= t)
                    return failure();
                t += dt;
                continue;
            }
        }

        // A fixed separating plane cannot close faster than the COM speed
        // along its normal plus both maximum angular point speeds.
        const float closing = glm::dot(relativeVelocity, axis) + angular;
        if (closing <= 0 || gap > closing * (duration - t) + tolerance)
            return {};
        const float next = std::min(duration, t + gap / closing);
        if (next <= t)
            return failure();
        t = next;
    }
    return failure();
}
} // namespace

LinearCast sweepMotion(const MovingShape &a, const MovingShape &b, float duration, float skin) {
    return advance<true>(MotionPath(a, a.center), MotionPath(b, a.center), a.velocity - b.velocity,
                         a.center, duration, skin);
}

std::optional<Impact> sweep(const MovingShape &a, const MovingShape &b, float duration) {
    return advance(MotionPath(a, a.center), MotionPath(b, a.center), a.velocity - b.velocity, a.center,
                   duration);
}

namespace {
template <class Target>
LinearCast linearAdvance(const MovingShape &a, const Target &b, float limit) {
    assert(a.spin == V(0) && limit >= 0 && limit <= 1);
    MovingShape sample = a;
    float time = 0;
    for (unsigned iteration = 0; iteration < 32; ++iteration) {
        // The current separating plane bounds the earliest possible impact.
        // Unlike rotating rigid pairs we need no angular bound or torque
        // centroid. Stop within the skin instead of chasing a sub-ulp root.
        const auto [axis, gap] = separation(sample, b);
        const float closing = glm::dot(a.velocity, axis);
        if (closing <= tolerance || gap > closing * (limit - time) + tolerance)
            return {};
        if (gap <= tolerance) {
            const auto patch = contact(sample, b, 2 * tolerance);
            if (!patch)
                return SweepExhausted{};
            const auto &p = patch->points[0];
            return Impact{time, axis, p.a, p.b};
        }
        const float next = std::min(limit, time + gap / closing);
        if (next <= time)
            return SweepExhausted{};
        time = next;
        sample.center = a.center + time * a.velocity;
    }
    return SweepExhausted{};
}
} // namespace

LinearCast sweepLinear(const MovingShape &a, const MovingShape &b, float limit) {
    assert(b.velocity == V(0) && b.spin == V(0));
    return linearAdvance(a, b, limit);
}

LinearCast sweepLinear(const MovingShape &a, const Facet &b, float limit) {
    // Reject tangential passes at the supporting plane before a shared
    // diagonal can contribute a spurious edge normal.
    const V n = glm::normalize(glm::cross(b.b - b.a, b.c - b.a));
    const float d = glm::dot(n, a.center - b.a);
    const float end = d + limit * glm::dot(n, a.velocity);
    if (std::min(d, end) >= Projection(a, -n).peak - tolerance ||
        std::max(d, end) <= -Projection(a, n).peak + tolerance)
        return {};
    return linearAdvance(a, b, limit);
}

std::optional<Impact> sweep(const MovingShape &a, const Facet &b, float duration) {
    const WallPath wall{{b.a - a.center, b.b - a.center, b.c - a.center}};
    const MotionPath path(a, a.center);
    if (path.angularSpeedBound == 0) {
        // A tangent pass over a shared diagonal approaches its rounded edge
        // from the side, but cannot cross the facet's supporting plane.
        const V n = glm::normalize(glm::cross(b.b - b.a, b.c - b.a));
        const float travel = std::abs(glm::dot(n, a.velocity)) * duration;
        const float error = std::min(tolerance, roundoff * (1.f + duration * glm::length(a.velocity)));
        if (travel <= error) {
            const float d = glm::dot(n, a.center - b.a);
            if (d - Projection(a, -n).peak - travel >= -error ||
                -d - Projection(a, n).peak - travel >= -error)
                return std::nullopt;
        }
    }
    return advance(path, wall, a.velocity, a.center, duration);
}
} // namespace omg::physics::rigid
