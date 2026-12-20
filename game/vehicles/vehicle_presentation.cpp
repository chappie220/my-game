#include "game/vehicles/vehicle_presentation.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cassert>

namespace omg::vehicles {
namespace {
namespace k = physics::vehicle;
using V = glm::vec3;
using M = glm::mat4;
VehicleDashboardData instruments(const k::VehicleSnapshot &s, VehicleCameraMode mode) {
    VehicleDashboardData d{};
    const auto &input = s.controls;
    d.mode = mode;
    d.kmh = 3.6f * glm::length(s.velocity);
    d.gear = s.gear;
    d.rpm = s.rpm;
    d.powerKW = s.powerKW;
    d.throttlePercent = 100 * input.throttle;
    d.brakePercent = 100 * input.brake;
    d.handbrake = input.handbrake;
    d.range = input.handbrake && d.kmh < .1f      ? GearDisplay::Park
              : input.neutral                     ? GearDisplay::Neutral
              : s.gear < 0                        ? GearDisplay::Reverse
              : s.driveType == k::Drive::electric ? GearDisplay::Drive
                                                  : GearDisplay::Numbered;
    d.waterDepth = s.waterDepth;
    d.fault = s.fault;
    d.overturned = s.overturned;
    d.righting = s.rightingActive;
    for (unsigned i = 0; i < s.count; ++i) {
        d.abs |= s.wheels[i].absActive;
        d.tcs |= s.wheels[i].tcsActive;
    }
    const float head = input.headlights ? 6.f : 0.f;
    const float brake = s.brakeLights ? 4.f : (input.headlights ? .35f : 0.f);
    const float reverse = s.reverseLights ? 3.f : 0.f;
    const auto signal = [&](k::TurnSignal side) {
        return s.signalSeconds < .4 && (input.indicator == side || input.indicator == k::TurnSignal::hazard)
                   ? 5.f
                   : 0.f;
    };
    d.lamps = {head,
               head,
               brake,
               brake,
               reverse,
               reverse,
               signal(k::TurnSignal::left),
               signal(k::TurnSignal::right)};
    return d;
}
} // namespace
VehiclePresentation::VehiclePresentation(std::shared_ptr<const VehicleAsset> asset)
    : asset_(std::move(asset)) {
    if (!asset_)
        throw std::invalid_argument("missing vehicle asset");
    transforms_.resize(asset_->nodes.size());
    draws_.reserve(asset_->parts.size());
    for (const auto &part : asset_->parts)
        draws_.push_back({part.mesh, 0, unsigned(part.mesh->indices.size()), true, !part.material.blended(),
                          M(1), part.material});
}
void VehiclePresentation::reload(const std::filesystem::path &path) {
    VehiclePresentation replacement(VehicleAsset::load(path, asset_->spec));
    if (paint_)
        replacement.paint(*paint_);
    *this = std::move(replacement);
}
void VehiclePresentation::paint(V color) {
    if (!glm::all(glm::greaterThanEqual(color, V(0))) || !glm::all(glm::lessThanEqual(color, V(1))))
        throw std::invalid_argument("invalid linear paint");
    paint_ = color;
    for (unsigned i = 0; i < draws_.size(); ++i)
        if (asset_->parts[i].paint)
            draws_[i].material.baseColor = color;
}
void VehiclePresentation::update(const k::VehicleSnapshot &previous, const k::VehicleSnapshot &current,
                                 double alpha, glm::dvec3 origin, VehicleCameraMode mode) {
    const auto &a = *asset_;
    const auto &s = a.spec;
    if (current.count != s.count || !std::isfinite(glm::length(origin)) ||
        (mode != VehicleCameraMode::Chase && mode != VehicleCameraMode::Cockpit))
        throw std::invalid_argument("invalid vehicle frame");
    const auto sample = k::interpolate(previous, current, alpha);
    const auto &body = sample.pose;
    if (!std::isfinite(glm::length(body.center)) || !(std::abs(glm::length(body.rotation) - 1.f) < .0001f))
        throw std::invalid_argument("invalid vehicle pose");
    pose_ = sample;
    dash_ = instruments(pose_, mode);
    auto &m = transforms_;
    for (NodeId id = 0; id < a.nodes.size(); ++id)
        m[id] = a.nodes[id].local;
    // The relative translation is rounded only after subtracting the floating origin.
    const M world = glm::translate(M(1), V(body.center - origin)) * glm::mat4_cast(body.rotation);
    m[a.chassis] = glm::translate(world, -s.com);
    float steering = 0;
    unsigned count = 0;
    for (unsigned i = 0; i < s.count; ++i) {
        const auto &wheel = pose_.wheels[i];
        const auto &w = s.wheels[i];
        const auto &ids = a.wheels[i];
        const V center = w.mount + w.axis * (w.travel - wheel.compression);
        m[ids.pivot] = glm::rotate(glm::translate(M(1), center), wheel.steer, V(0, 0, 1));
        m[ids.roll] = glm::rotate(m[ids.roll], wheel.roll, V(0, 1, 0));
        if (w.steering) {
            steering += wheel.steer;
            ++count;
        }
    }
    assert(count);
    m[a.steering] = glm::rotate(m[a.steering], -steering * 15.f / float(count), V(1, 0, 0));
    for (unsigned i = 0; i < s.doorCount; ++i) {
        const auto &door = s.doors[i];
        m[a.doors[i]] = glm::rotate(glm::translate(M(1), door.hinge), pose_.doors[i], door.axis);
    }
    for (NodeId i = 1; i < a.nodes.size(); ++i)
        m[i] = m[*a.nodes[i].parent] * m[i];
    for (unsigned i = 0; i < draws_.size(); ++i) {
        auto &d = draws_[i];
        const auto &p = a.parts[i];
        d.model = m[p.node];
        if (p.lamp)
            d.material.emissive =
                p.material.emissive + p.material.baseColor * dash_.lamps[unsigned(*p.lamp)];
    }
}
std::optional<M> VehiclePresentation::driver(const SeatedDriver &rig) const {
    const auto state = pose_.seats[0].state;
    if (state != k::OccupantState::Seated && state != k::OccupantState::OpeningToExit)
        return {};
    return transforms_[asset_->seats[0]] * rig.hipFromModel;
}
} // namespace omg::vehicles
