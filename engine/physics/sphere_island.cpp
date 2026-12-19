#include "engine/physics/sphere_island.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace omg::physics {
namespace {
constexpr float h = static_cast<float>(SphereIsland::fixedDelta / SphereIsland::substeps);
constexpr float skin = 0.0005f;
constexpr float bounceThreshold = 0.5f;
// Energy injected by aggressive velocity bias is recycled by warm starting.
// The 8-body regression measures the whole settling window, not just its last tick.
constexpr float penetrationGain = 0.015f;

template<class V> bool finite(V v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
} // namespace

SphereIsland::SphereIsland(std::span<const Sphere> input, Plane plane, Material material,
                           std::pmr::memory_resource &r)
    : plane_(plane), material_(material), ids_(&r), previous_(&r), current_(&r),
      radius_(&r), inverseMass_(&r), inverseInertia_(&r), velocity_(&r), spin_(&r),
      cache_(&r), work_{Array<glm::vec3>(&r), Array<glm::vec3>(&r), Array<glm::vec3>(&r),
                       Array<glm::quat>(&r), Array<float>(&r), Array<Contact>(&r), Array<Contact>(&r)} {
    if (input.empty() || input.size() > 256)
        throw std::invalid_argument("reference island requires 1..256 bodies");
    if (!finite(plane.point) || !(std::abs(glm::length(plane.normal) - 1.f) < 1.e-5f))
        throw std::invalid_argument("expected a finite plane with a unit normal");
    if (!(material.dynamicFriction >= 0 && material.staticFriction >= material.dynamicFriction &&
          std::isfinite(material.staticFriction) && material.restitution >= 0 &&
          material.restitution <= 1 && material.linearDamping >= 0 && material.angularDamping >= 0 &&
          std::isfinite(material.linearDamping) && std::isfinite(material.angularDamping)))
        throw std::invalid_argument("invalid contact material");

    Array<Sphere> sorted(input.begin(), input.end(), &r);
    std::ranges::sort(sorted, {}, &Sphere::id);
    const auto n = sorted.size() + 1;
    ids_.reserve(n - 1);
    previous_.resize(n);
    current_.resize(n);
    radius_.resize(n);
    inverseMass_.resize(n);
    inverseInertia_.resize(n);
    velocity_.resize(n);
    spin_.resize(n);
    current_[0] = {plane.point};
    for (const auto &s : sorted) {
        if (!s.id || (!ids_.empty() && ids_.back() == s.id))
            throw std::invalid_argument("zero or duplicate body ID");
        if (!finite(s.pose.center) || !(std::abs(glm::length(s.pose.rotation) - 1.f) < 1.e-5f) ||
            !finite(s.velocity) || !finite(s.spin) ||
            !(s.radius > 0 && std::isfinite(s.radius) && s.mass > 0 && std::isfinite(s.mass)))
            throw std::invalid_argument("invalid solid sphere");
        ids_.push_back(s.id);
        const auto i = ids_.size();
        current_[i] = s.pose;
        radius_[i] = s.radius;
        inverseMass_[i] = 1.f / s.mass;
        inverseInertia_[i] = 2.5f * inverseMass_[i] / (s.radius * s.radius);
        if (!(inverseInertia_[i] > 0 && std::isfinite(inverseInertia_[i])))
            throw std::invalid_argument("sphere inertia outside solver range");
        velocity_[i] = s.velocity;
        spin_[i] = s.spin;
    }
    previous_ = current_;
    work_.velocity.resize(n);
    work_.spin.resize(n);
    work_.displacement.resize(n);
    work_.rotation.resize(n);
    work_.flight.resize(n);
    const auto pairs = n * (n - 1) / 2;
    cache_.reserve(pairs);
    work_.first.reserve(pairs);
    work_.second.reserve(pairs);
}

std::size_t SphereIsland::slot(std::size_t index) const {
    if (index >= ids_.size())
        throw std::out_of_range("invalid island body index");
    return index + 1;
}

Pose SphereIsland::sample(std::size_t index, double alpha) const {
    assert(alpha >= 0 && alpha <= 1);
    const auto i = slot(index);
    const auto &a = previous_[i];
    const auto &b = current_[i];
    return {a.center + alpha * (b.center - a.center),
            glm::normalize(glm::slerp(a.rotation, b.rotation, static_cast<float>(alpha)))};
}

glm::vec3 SphereIsland::relative(const Contact &c) const {
    return work_.velocity[c.b] - work_.velocity[c.a] -
           glm::cross(radius_[c.b] * work_.spin[c.b] + radius_[c.a] * work_.spin[c.a], c.normal);
}

void SphereIsland::apply(const Contact &c, glm::vec3 impulse) {
    const auto torque = glm::cross(c.normal, impulse);
    work_.velocity[c.a] -= inverseMass_[c.a] * impulse;
    work_.velocity[c.b] += inverseMass_[c.b] * impulse;
    work_.spin[c.a] -= (radius_[c.a] * inverseInertia_[c.a]) * torque;
    work_.spin[c.b] -= (radius_[c.b] * inverseInertia_[c.b]) * torque;
}

void SphereIsland::generate(std::span<const Contact> last, Array<Contact> &out, StepResult &stats) {
    out.clear();
    stats.candidates += ids_.size() * (ids_.size() + 1) / 2;
    for (std::size_t a = 0; a < current_.size(); ++a) {
        for (auto b = a + 1; b < current_.size(); ++b) {
            // Subtract the double anchors before narrowing. No absolute float positions.
            const auto base = current_[b].center - current_[a].center;
            const auto delta = work_.displacement[b] - work_.displacement[a];
            const float reach = radius_[a] + radius_[b];
            glm::vec3 normal;
            float gap;
            if (a == 0) {
                normal = plane_.normal;
                gap = float(glm::dot(base, glm::dvec3(normal))) + glm::dot(delta, normal) - reach;
                // Include an approaching plane before the predicted drift crosses it.
                if (gap > skin && gap + h * glm::dot(work_.velocity[b], normal) > 0)
                    continue;
            } else {
                const auto offset = glm::vec3(base) + delta;
                const float d2 = glm::dot(offset, offset);
                if (d2 > (reach + skin) * (reach + skin))
                    continue;
                if (d2 == 0)
                    throw std::domain_error("coincident sphere centers have no contact normal");
                const float d = std::sqrt(d2);
                normal = offset / d;
                gap = d - reach;
            }

            const float inv = inverseMass_[a] + inverseMass_[b];
            // For a solid sphere r^2/I = 2.5/m along either tangent.
            Contact c{a, b, normal, 0, 1.f / inv, 1.f / (3.5f * inv)};
            const float vn = glm::dot(work_.velocity[b] - work_.velocity[a], normal);
            c.target = gap > 0 ? -gap / h : -penetrationGain * gap / h;
            if (a == 0 && gap > 0 && vn < 0 && gap + h * vn <= 0) {
                work_.flight[b] = gap / -vn;
                c.target = 0;
            }
            if (vn < -bounceThreshold && (gap <= 0 || (a == 0 && work_.flight[b] > 0)))
                c.target = std::max(c.target, -material_.restitution * vn);

            while (!last.empty() && std::pair{last.front().a, last.front().b} < std::pair{a, b})
                last = last.subspan(1);
            if (!last.empty() && last.front().a == a && last.front().b == b &&
                glm::dot(last.front().normal, normal) > 0.95f) {
                const auto &old = last.front();
                c.impulse = old.impulse;
                c.friction = old.friction - normal * glm::dot(old.friction, normal);
                ++stats.warmStarts;
            }
            out.push_back(c);
        }
    }
    stats.contacts += out.size();
}

void SphereIsland::solve(Contact &c) {
    const float vn = glm::dot(work_.velocity[c.b] - work_.velocity[c.a], c.normal);
    const float old = c.impulse;
    c.impulse = std::max(0.f, old + c.normalMass * (c.target - vn));
    apply(c, (c.impulse - old) * c.normal);

    const auto v = relative(c);
    auto trial = c.friction - c.tangentMass * (v - glm::dot(v, c.normal) * c.normal);
    const float limit = material_.staticFriction * c.impulse;
    const float length2 = glm::dot(trial, trial);
    if (length2 > limit * limit)
        trial *= material_.dynamicFriction * c.impulse / std::sqrt(length2);
    apply(c, trial - c.friction);
    c.friction = trial;
}

Coverage SphereIsland::drift(std::size_t i, float duration, const Environment &env) {
    const auto start = current_[i].center + glm::dvec3(work_.displacement[i]);
    work_.displacement[i] += duration * work_.velocity[i];
    const auto end = current_[i].center + glm::dvec3(work_.displacement[i]);
    auto &q = work_.rotation[i];
    q = glm::normalize(q + (0.5f * duration) * glm::quat(0.f, work_.spin[i]) * q);
    return env.coverage({start, end, radius_[i]});
}

StepResult SphereIsland::step(const Environment &env) {
    StepResult stats{StepStatus::advanced};
    const auto n = current_.size();
    std::ranges::fill(work_.displacement, glm::vec3(0));
    std::ranges::copy(velocity_, work_.velocity.begin());
    std::ranges::copy(spin_, work_.spin.begin());
    for (std::size_t i = 1; i < n; ++i)
        work_.rotation[i] = current_[i].rotation;

    auto *last = &cache_;
    auto *next = &work_.first;
    const auto freeze = [&] {
        // Collapse the render interval too. No speculative state survives.
        std::ranges::copy(current_, previous_.begin());
        stats.status = StepStatus::waitingForCoverage;
        return stats;
    };
    for (unsigned sub = 0; sub < substeps; ++sub) {
        std::ranges::fill(work_.flight, 0.f);
        for (std::size_t i = 1; i < n; ++i) {
            const auto p = current_[i].center + glm::dvec3(work_.displacement[i]);
            const auto gravity = env.gravity(p);
            if (!finite(gravity))
                throw std::domain_error("non-finite acceleration from gravity field");
            work_.velocity[i] = (work_.velocity[i] + h * gravity) /
                                (1.f + h * material_.linearDamping);
            work_.spin[i] /= 1.f + h * material_.angularDamping;
        }
        generate(*last, *next, stats);
        for (std::size_t i = 1; i < n; ++i)
            if (work_.flight[i] > 0 && drift(i, work_.flight[i], env) == Coverage::pending)
                return freeze();
        for (const auto &c : *next)
            apply(c, c.impulse * c.normal + c.friction);
        for (unsigned pass = 0; pass < iterations; ++pass)
            for (auto &c : *next)
                solve(c);
        last = next;
        next = next == &work_.first ? &work_.second : &work_.first;

        for (std::size_t i = 1; i < n; ++i)
            if (drift(i, h - work_.flight[i], env) == Coverage::pending)
                return freeze();
    }
    cache_.swap(*last);
    velocity_.swap(work_.velocity);
    spin_.swap(work_.spin);
    std::ranges::copy(current_, previous_.begin());
    for (std::size_t i = 1; i < n; ++i) {
        current_[i].center += glm::dvec3(work_.displacement[i]);
        current_[i].rotation = work_.rotation[i];
    }
    return stats;
}
} // namespace omg::physics
