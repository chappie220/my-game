#pragma once

#include "engine/physics/character_coupling.hpp"
#include "engine/physics/character_motor.hpp"

namespace omg::physics::character_detail {
struct DoorPose {
    const DoorLeaf &leaf;
    float angle;
    DoorStatus status;
};

struct Interactions {
    const rigid::World &world;
    const CouplingConfig &config;
    BodyId id;
    std::uint64_t tick;
    std::span<PushRequest> requests;
    std::optional<DoorPose> door;
    std::optional<rigid::BodyHandle> exclude;
    V transport{};
    std::size_t count{};
    Obstruction obstruction = Obstruction::clear;
    bool checkingTransport{};
    std::span<const DoorLeaf> leaves{};
};
inline V pointVelocity(const rigid::State &s, D p) {
    return s.velocity + glm::cross(s.spin, V(p - s.current.center));
}

Trial<DoorPose> turnDoor(const Motor &, DoorMotion);
struct Arrival {
    Contact contact;
    V displacement;
};
Trial<std::optional<Arrival>> incoming(const Motor &, const Interactions &, V carry,
                                       std::optional<rigid::BodyHandle> pusher = {});
} // namespace omg::physics::character_detail
