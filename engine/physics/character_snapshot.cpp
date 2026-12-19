#include "engine/physics/character_snapshot.hpp"

#include <cmath>
#include <stdexcept>

namespace omg::physics {
namespace {
using D = glm::dvec3;
using M = glm::dmat3;

bool valid(const CharacterPose &p) {
    return std::isfinite(glm::length(p.foot)) && std::abs(glm::length(p.up) - 1) < 1.e-5f &&
           std::abs(glm::length(p.forward) - 1) < 1.e-5f && std::abs(glm::dot(p.up, p.forward)) < 1.e-5f &&
           (p.stance == Stance::standing || p.stance == Stance::crouching);
}

// Intersect the finite ray with a convex part in its own coordinates.
// Round parts use the side cylinder and two spherical ends.
struct Entry {
    double distance;
    D normal;
};
struct PartRay {
    D p, v;
    double limit;

    std::optional<Entry> rounded(double radius, double half) const {
        std::optional<Entry> best;
        auto root = [&](D q, D velocity, bool cylinder) {
            const double a = glm::dot(velocity, velocity), b = glm::dot(q, velocity);
            const double disc = b * b - a * (glm::dot(q, q) - radius * radius);
            if (a == 0 || disc < 0)
                return;
            const double t = (-b - std::sqrt(disc)) / a;
            if (t >= 0 && t <= limit && (!best || t < best->distance) &&
                (!cylinder || std::abs(p.z + v.z * t) <= half))
                best = Entry{t, glm::normalize(q + t * velocity)};
        };
        root(p - D(0, 0, half), v, false);
        if (half > 0) {
            root(p + D(0, 0, half), v, false);
            root({p.x, p.y, 0}, {v.x, v.y, 0}, true);
        }
        return best;
    }
    std::optional<Entry> operator()(rigid::Ball b) const { return rounded(b.radius, 0); }
    std::optional<Entry> operator()(rigid::Capsule c) const { return rounded(c.radius, c.halfLength); }

    template<class Shape> std::optional<Entry> operator()(const Shape &shape) const {
        double exit = limit;
        std::optional<Entry> entry;
        auto clip = [&](D n, double extent) {
            const double d = glm::dot(v, n), gap = extent - glm::dot(p, n);
            if (d == 0)
                return gap >= 0;
            const double t = gap / d;
            if (d > 0)
                exit = std::min(exit, t);
            else if (!entry || t > entry->distance)
                entry = Entry{t, n};
            return exit >= 0 && (!entry || entry->distance <= exit);
        };
        if constexpr (std::is_same_v<Shape, rigid::Box>) {
            for (int i = 0; i < 3; ++i)
                if (!clip(M(1)[i], shape.half[i]) || !clip(-M(1)[i], shape.half[i]))
                    return {};
        } else {
            for (std::size_t i = 0; i < shape.faces().size(); ++i) {
                const D n(shape.normals()[i]);
                if (!clip(n, glm::dot(n, D(shape.vertices()[shape.faces()[i].front()]))))
                    return {};
            }
        }
        return entry && entry->distance >= 0 ? entry : std::nullopt;
    }
};
} // namespace

DeckSnapshot::DeckSnapshot(const rigid::World &world, rigid::BodyHandle handle, CharacterStepStatus status)
    : geometry_(world.geometry(handle)), body_(*world.state(handle)) {
    if (status != CharacterStepStatus::advanced)
        body_.previous = body_.current;
}

Pose DeckSnapshot::sample(double alpha) const {
    Pose out;
    rigid::Snapshot{{&body_, 1}}.interpolate(alpha, {&out, 1});
    return out;
}

std::optional<rigid::Hit> DeckSnapshot::probe(const rigid::WorldRay &ray, double alpha) const {
    const double length = glm::length(ray.direction);
    if (!(length > 0 && std::isfinite(length) && std::isfinite(glm::length(ray.origin)) &&
          ray.maxDistance >= 0 && std::isfinite(ray.maxDistance)))
        throw std::invalid_argument("invalid deck probe");
    const auto pose = sample(alpha);
    const M axes(glm::normalize(glm::dquat(pose.rotation)));
    const D direction = ray.direction / length;
    std::optional<rigid::Hit> best;
    for (std::size_t i = 0; i < geometry_->size(); ++i) {
        const auto &part = (*geometry_)[i];
        const M rotation = axes * M(part.axes);
        const M inverse = glm::transpose(rotation);
        PartRay local{inverse * ((ray.origin - pose.center) - axes * D(part.offset)),
                      inverse * direction, best ? best->distance : ray.maxDistance};
        if (auto hit = std::visit(local, part.shape))
            best = rigid::Hit{body_.id, i, hit->distance, ray.origin + direction * hit->distance,
                              glm::normalize(rotation * hit->normal)};
    }
    return best;
}

CharacterPose CharacterSnapshot::sample(double alpha) const {
    return interpolate(previous, current, alpha);
}

rigid::LocalFrame CharacterSnapshot::frame(double alpha) const {
    if (!(alpha >= 0 && alpha <= 1))
        throw std::invalid_argument("invalid grid interpolation fraction");
    if (!grid)
        return {};
    const auto &[a, b] = *grid;
    if (alpha == 0)
        return a;
    if (alpha == 1 || (a.origin == b.origin && a.axes == b.axes))
        return b;
    const auto rotation = glm::slerp(glm::quat_cast(a.axes), glm::quat_cast(b.axes), alpha);
    return {a.origin + alpha * (b.origin - a.origin), glm::mat3_cast(glm::normalize(rotation))};
}

CharacterSnapshot capture(const CharacterCoupling &actor, const CoupledResult &result,
                          const rigid::World &world, YawSample consumed, std::optional<GridFrames> grid) {
    if (actor.inGrid() != grid.has_value())
        throw std::invalid_argument("snapshot and simulation spaces differ");
    const auto &c = actor.controller();
    const auto &m = result.movement;
    const bool landed = m.from == LocomotionState::Airborne && c.support() == Support::grounded;
    CharacterSnapshot s{c.previous(), c.current(), c.velocity(), c.support(), m.to, m.action, landed,
                        actor.locomotion().tick(), consumed, grid, {}, result.appliedYaw, actor.fixedDelta()};
    if (result.support)
        s.deck.emplace(world, *result.support, m.status);
    if (m.status != CharacterStepStatus::advanced && s.grid)
        s.grid->previous = s.grid->current;
    return s;
}

rigid::SnapshotPublish CharacterExchange::publish(const CharacterSnapshot &s) {
    if (!valid(s.previous) || !valid(s.current) || !std::isfinite(glm::length(s.velocity)) ||
        !std::isfinite(s.consumed.radians) || !std::isfinite(s.appliedYaw) ||
        !(s.fixedDelta > 0 && std::isfinite(s.fixedDelta)))
        throw std::invalid_argument("invalid character snapshot");
    if (s.grid) {
        for (const auto *f : {&s.grid->previous, &s.grid->current}) {
            const M metric = glm::transpose(f->axes) * f->axes;
            if (!std::isfinite(glm::length(f->origin)) || !(glm::determinant(f->axes) > 0))
                throw std::invalid_argument("invalid snapshot grid");
            for (int i = 0; i < 3; ++i)
                if (!(glm::length(metric[i] - M(1)[i]) < 1.e-9))
                    throw std::invalid_argument("invalid snapshot basis");
        }
    }
    return store(s);
}
} // namespace omg::physics
