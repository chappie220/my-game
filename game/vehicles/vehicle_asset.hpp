#pragma once
#include "engine/physics/vehicle_spec.hpp"
#include "engine/renderer/material.hpp"
#include "engine/renderer/mesh.hpp"
#include <filesystem>
#include <string>

namespace omg::vehicles {
using NodeId = unsigned;
enum class Lamp {
    headLeft,
    headRight,
    brakeLeft,
    brakeRight,
    reverseLeft,
    reverseRight,
    turnLeft,
    turnRight,
    count
};
struct WheelNodes {
    NodeId pivot, hub, roll, tire, disc, caliper;
};
struct VehicleNode {
    std::string name;
    std::optional<NodeId> parent;
    glm::mat4 local, bind; // relative to parent and chassis, respectively
};
struct VehiclePart {
    NodeId node;
    std::shared_ptr<const Mesh> mesh;
    Material material;
    bool paint;
    std::optional<Lamp> lamp;
};
// Topologically sorted, +X forward, +Y left, +Z up. Origin is the box centre.
struct VehicleAsset {
    physics::vehicle::VehicleSpec spec;
    std::vector<VehicleNode> nodes;
    std::vector<VehiclePart> parts;
    unsigned opaqueCount;
    NodeId chassis, glass, interior, steering, cockpit, hood, cargo;
    std::array<NodeId, 2> screens;
    std::array<NodeId, physics::vehicle::maxSeats> seats{};
    std::array<NodeId, physics::vehicle::maxDoors> doors{}, sideGlass{};
    std::array<WheelNodes, physics::vehicle::maxWheels> wheels{};
    std::array<NodeId, unsigned(Lamp::count)> lamps;
    glm::vec3 socket(NodeId id) const { return glm::vec3(nodes[id].bind[3]); }
    static std::shared_ptr<const VehicleAsset> load(const std::filesystem::path &,
                                                    const physics::vehicle::VehicleSpec &);
};
std::filesystem::path vehicleDirectory();
} // namespace omg::vehicles
