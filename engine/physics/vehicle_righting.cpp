#include "engine/physics/vehicle_righting.hpp"
#include "engine/physics/continuous.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg::physics::vehicle::detail {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
using M = glm::mat3;
using Frame = rigid::LocalFrame;
enum class Clearance { clear, obstructed, pending };

// The roll arc is contained by a cylinder about the forward axis. Reserve
// the entire enclosing box from touchdown to peak lift, not just the two
// endpoint poses. Pitch contributes a projection of the longitudinal extent.
Clearance clearance(const Vehicle &v, const rigid::StaticView &view, const rigid::World &world, Frame floor,
                    double length, double radius) {
    constexpr double floorGap = .015;
    const D half(length + .12, radius + .12, radius + .20);
    const Frame zone{floor.origin + floor.axes[2] * (half.z + floorGap), floor.axes};
    const D size =
        glm::abs(zone.axes[0]) * half.x + glm::abs(zone.axes[1]) * half.y + glm::abs(zone.axes[2]) * half.z;
    const D lo = zone.origin - size, hi = zone.origin + size;
    if (view.coverage({lo, hi, 0}) == Coverage::pending)
        return Clearance::pending;

    const rigid::Shape envelope = rigid::Box{V(half)};
    bool blocked = false;
    auto inspect = [&](const rigid::WorldTriangle &t) {
        const rigid::Facet triangle{zone.point(t.a), zone.point(t.b), zone.point(t.c)};
        if (rigid::collideFacet(envelope, {}, M(1), triangle, 0))
            blocked = true;
    };
    view.visit(lo, hi, &inspect, [](void *ctx, const rigid::CookedChunk &, const rigid::WorldTriangle &t) {
        (*static_cast<decltype(inspect) *>(ctx))(t);
    });
    auto obstacle = [&](const rigid::PartView &part) {
        if (part.state.handle == v.body || part.filter.layer != rigid::Layer::core ||
            !(part.filter.mask & 1u))
            return;
        const auto &pose = part.state.current;
        const M axes = M(glm::transpose(zone.axes)) * glm::mat3_cast(pose.rotation);
        if (rigid::collide(envelope, {}, M(1), part.shape, zone.point(pose.center) + axes * part.offset,
                           axes * part.axes, 0))
            blocked = true;
    };
    world.visitParts(lo, hi, &obstacle, [](void *ctx, const rigid::PartView &part) {
        (*static_cast<decltype(obstacle) *>(ctx))(part);
    });
    if (blocked)
        return Clearance::obstructed;

    // Do not recover onto a bridge lip or a hole. All wheel locations in the
    // upright pose require real support within their remaining droop.
    for (unsigned i = 0; i < v.spec.count; ++i) {
        const auto &w = v.spec.wheels[i];
        const D offset = D(w.mount - v.spec.com + w.axis * w.staticLength);
        const D probe = floor.origin + floor.axes * D(offset.x, offset.y, .1);
        auto support =
            rigid::cast(view, rigid::WorldRay{probe, -floor.axes[2], .1 + w.travel - w.staticLength});
        if (std::holds_alternative<rigid::Pending>(support))
            return Clearance::pending;
        const auto *hit = std::get_if<rigid::Hit>(&support);
        if (!hit || glm::dot(hit->normal, floor.axes[2]) < .8)
            return Clearance::obstructed;
    }
    return Clearance::clear;
}
} // namespace

Coverage righting(Vehicle &v, const rigid::State &body, const rigid::StaticView &view,
                  const rigid::World &world, V gravity, Wrench &external, double dt) {
    auto &out = v.trial;
    const auto &s = v.spec;
    if (gravity == V(0)) {
        if (v.rightingRequested || out.rightingActive)
            throw std::domain_error("righting requires a gravity reference");
        out.overturned = false;
        out.invertedSeconds = 0;
        return Coverage::ready;
    }
    const D up = -glm::normalize(D(gravity));
    const auto attitude = glm::normalize(glm::dquat(body.current.rotation));
    const auto axes = glm::mat3_cast(attitude);
    const bool slow = glm::length(body.velocity) <= .65f && glm::length(body.spin) <= .55f;
    if (!out.rightingActive) {
        const bool tipped = glm::dot(axes[2], up) < .25;
        out.invertedSeconds = tipped && slow ? out.invertedSeconds + dt : 0.;
        out.overturned = out.invertedSeconds >= .5 - 1.e-12;
        if (!v.rightingRequested)
            return Coverage::ready;
        if (!slow || !out.overturned) {
            out.righting = slow ? RightingStatus::notOverturned : RightingStatus::movingTooFast;
            return Coverage::ready;
        }
    }
    auto reject = [&] {
        out.rightingActive = false;
        out.righting = RightingStatus::obstructed;
        return Coverage::ready;
    };
    const D extent = D(s.half + glm::abs(s.com));
    const double bound = glm::length(extent);
    const D center = body.current.center;
    const auto ground = rigid::cast(view, rigid::WorldRay{center, -up, bound + .6});
    if (std::holds_alternative<rigid::Pending>(ground))
        return Coverage::pending;
    const auto *support = std::get_if<rigid::Hit>(&ground);
    if (!support || glm::dot(support->normal, up) < .8)
        return reject();

    const double pitch = glm::dot(axes[0], up);
    const D horizontal = axes[0] - up * pitch;
    const D forward = glm::length(horizontal) > 1.e-6 ? glm::normalize(horizontal)
                                                      : glm::normalize(glm::cross(axes[1], up));
    const Frame floor{support->point, {forward, glm::cross(up, forward), up}};
    const double radius = std::min(bound, std::hypot(extent.y, extent.z) + std::abs(pitch) * extent.x);
    // The chassis also needs continuous broad-phase coverage en route
    // to peak lift. Check this before applying the first force.
    if (view.coverage({center, support->point + up * (radius + .20), float(bound + .01)}) ==
        Coverage::pending)
        return Coverage::pending;
    const auto space = clearance(v, view, world, floor, bound, radius);
    if (space == Clearance::pending)
        return Coverage::pending;
    if (space == Clearance::obstructed)
        return reject();

    auto error = glm::quat_cast(floor.axes) * glm::conjugate(attitude);
    if (error.w < 0)
        error = -error;
    const D along(error.x, error.y, error.z);
    const double sine = glm::length(along);
    const double angle = 2 * std::atan2(sine, error.w);
    const double height = support->distance;
    double landing = s.half.z + s.com.z;
    for (unsigned i = 0; i < s.count; ++i) {
        const auto &w = s.wheels[i];
        landing = std::max(landing, double(w.radius - w.mount.z + s.com.z - w.axis.z * w.staticLength));
    }
    if (angle < .01 && std::abs(height - landing) < .025 && glm::length(body.velocity) < .15 &&
        glm::length(body.spin) < .08) {
        out.rightingActive = out.overturned = false;
        out.invertedSeconds = 0;
        out.righting = RightingStatus::completed;
        return Coverage::ready;
    }

    out.righting = RightingStatus::active;
    out.rightingActive = true;
    // Gravity-compensated lift PD, then shortest-arc angular rate servo.
    // Wait for corner clearance before rolling. The last few degrees are
    // damped during descent. World owns all integration, CCD and contacts.
    const double target = angle > .10 ? radius + .20 : landing;
    const D acceleration = up * (42. * (target - height)) - 13. * D(body.velocity);
    external.force += V((acceleration - D(gravity)) * double(s.mass));
    D rate{};
    if (sine > 0 && (height > radius + .035 || angle < .30))
        rate = along * (2.1 * std::tanh(angle * 2.5) / sine);
    const auto inertia = axes * glm::inverse(glm::dmat3(v.inverse)) * glm::transpose(axes);
    external.torque += V(inertia * (14. * (rate - D(body.spin))));
    return Coverage::ready;
}
} // namespace omg::physics::vehicle::detail
