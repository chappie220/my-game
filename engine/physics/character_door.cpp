#include "engine/physics/character_obstacles.hpp"
#include <numbers>

namespace omg::physics {
DoorLeaf::DoorLeaf(rigid::LocalFrame hinge, DoorBox panel, DoorBox handle, float angle)
    : hinge_(hinge), boxes_{panel, handle}, angle_(angle) {
    if (!std::isfinite(angle) || !std::isfinite(glm::length(hinge.origin)) ||
        !(glm::determinant(hinge.axes) > 0))
        throw std::invalid_argument("invalid hinge");
    const auto metric = glm::transpose(hinge.axes) * hinge.axes;
    for (int i = 0; i < 3; ++i)
        if (!(glm::length(metric[i] - glm::dmat3(1)[i]) < 1.e-9))
            throw std::invalid_argument("invalid hinge axes");
    for (const auto &box : boxes_)
        if (!std::isfinite(glm::length(box.center)) || !std::isfinite(glm::length(box.half)) ||
            glm::any(glm::lessThanEqual(box.half, glm::vec3(0))))
            throw std::invalid_argument("invalid door box");
}

namespace character_detail {
namespace {
using P = glm::dvec2;
constexpr double circle = 2 * std::numbers::pi;

// In the rotating leaf frame an upright capsule traces a circle. Intersect
// that circle with four offset sides and four corner arcs of the actual box.
void clipArc(P p, P center, P half, double radius, double from, double sign, double &travel) {
    const P lo = center - half, hi = center + half;
    const double orbit = glm::length(p);
    const double start = std::atan2(p.y, p.x) - from;
    const P initial = orbit * P(std::cos(start), std::sin(start));
    const P separation = initial - glm::clamp(initial, lo, hi);
    if (glm::length(separation) <= radius &&
        glm::dot(P(sign * initial.y, -sign * initial.x), separation) < 0) {
        travel = 0;
        return;
    }
    auto consider = [&](P q, P normal) {
        const P velocity(sign * q.y, -sign * q.x);
        if (glm::dot(velocity, normal) >= 0)
            return;
        const double angle = std::atan2(q.y, q.x);
        double t = std::fmod(sign * (start - angle), circle);
        if (t < -1.e-6)
            t += circle;
        travel = std::min(travel, std::max(0., t));
    };
    for (double side : {-1., 1.}) {
        for (int i = 0; i < 2; ++i) {
            P q(0), n(0);
            n[i] = side;
            q[i] = center[i] + side * (half[i] + radius);
            const double rest = orbit * orbit - q[i] * q[i];
            if (rest < 0)
                continue;
            for (double s : {-1., 1.}) {
                q[1-i] = s * std::sqrt(rest);
                if (q[1-i] >= lo[1-i] && q[1-i] <= hi[1-i])
                    consider(q, n);
            }
        }
        for (double sy : {-1., 1.}) {
            const P quadrant(side, sy);
            const P corner = center + quadrant * half;
            const double distance = glm::length(corner);
            if (distance == 0 || distance > orbit + radius || distance < std::abs(orbit - radius))
                continue;
            const P along = corner / distance;
            const double x = (orbit * orbit - radius * radius + distance * distance) / (2 * distance);
            const double y = std::sqrt(std::max(0., orbit * orbit - x * x));
            for (double s : {-1., 1.}) {
                const P q = x * along + s * y * P(-along.y, along.x);
                if (glm::all(glm::greaterThanEqual((q - corner) * quadrant, P(0))))
                    consider(q, q - corner);
            }
        }
    }
}
} // namespace

Trial<DoorPose> turnDoor(const Motor &m, DoorMotion command) {
    const auto &leaf = command.leaf;
    if (!std::isfinite(command.target))
        throw std::invalid_argument("invalid target angle");
    const auto &frame = leaf.hinge();
    const D foot = glm::transpose(frame.axes) * (m.frame.origin - frame.origin);
    const D up = glm::transpose(frame.axes) * m.frame.axes[2];
    const double delta = double(command.target) - leaf.angle();
    const double sign = std::copysign(1., delta);
    double travel = std::abs(delta);
    for (const auto &box : leaf.boxes()) {
        const D corner = glm::abs(D(box.center)) + D(box.half);
        const double reach = glm::length(P(corner));
        const D center = frame.origin + frame.axes[2] * double(box.center.z);
        // Axis-aligned envelope of the swept cylinder in active-space axes.
        const D extent = reach * glm::sqrt(glm::max(D(0), D(1) - frame.axes[2] * frame.axes[2])) +
                         glm::abs(frame.axes[2]) * double(box.half.z);
        if (m.scene.coverage({center - extent, center + extent, 0}) == Coverage::pending)
            return std::unexpected(Status::waitingForCoverage);
        if (travel == 0)
            continue;
        if (glm::length(P(up)) < 1.e-7) {
            const double a = foot.z + up.z * m.cfg.radius;
            const double b = foot.z + up.z * (m.height - m.cfg.radius);
            const double dz = std::max({0., box.center.z - box.half.z - std::max(a, b),
                                        std::min(a, b) - box.center.z - box.half.z});
            if (dz < m.radius()) {
                const double radius = std::sqrt(double(m.radius()) * m.radius() - dz * dz);
                clipArc(P(foot), P(box.center), P(box.half), radius, leaf.angle(), sign, travel);
            }
        } else {
            // For an inclined hinge the projection is no longer a disc.
            const glm::mat3 relative(glm::transpose(m.frame.axes) * frame.axes);
            const auto rotation = relative * glm::mat3_cast(glm::angleAxis(leaf.angle(), vertical));
            const V offset = rotation * box.center;
            const rigid::Shape shape = rigid::Box{box.half}, capsule = m.capsule();
            const float angle = float(sign * std::min(travel, circle));
            const rigid::MovingShape rotor{shape, m.frame.point(frame.origin) + offset, rotation, {},
                                           relative[2] * angle, offset};
            const rigid::MovingShape still{capsule, vertical * (.5f * m.height), glm::mat3(1), {}, {}};
            const auto result = rigid::sweepMotion(still, rotor, 1, m.cfg.skin);
            if (std::holds_alternative<rigid::SweepExhausted>(result))
                return std::unexpected(Status::sweepExhausted);
            if (const auto *hit = std::get_if<rigid::Impact>(&result))
                travel = std::abs(angle * hit->time);
        }
    }
    if (travel < std::abs(delta))
        return DoorPose{leaf, float(leaf.angle() + sign * travel), DoorStatus::doorBlocked};
    return DoorPose{leaf, command.target, delta == 0 ? DoorStatus::unchanged : DoorStatus::moved};
}
} // namespace character_detail
} // namespace omg::physics
