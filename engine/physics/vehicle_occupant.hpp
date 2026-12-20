#pragma once
#include "engine/physics/vehicle_controller.hpp"

namespace omg::physics::vehicle::detail {
struct Vehicle;
struct DoorScene {
    const rigid::StaticView &view;
    const rigid::World &world;
    const rigid::Gravity &gravity;
    std::span<const CharacterCoupling> nearby;
};
struct SeatBinding {
    CharacterCoupling *rider{}; // borrowed until exit or cancellation
    OccupantState phase{};
    unsigned door{};
    CharacterPose landing{};
    void bind(CharacterPose pose, glm::vec3 velocity, bool seat) const {
        rider->seatPose(pose, velocity, seat);
    }
};
struct Passengers {
    std::array<SeatBinding, maxSeats> links{};
    bool occupied() const;
    bool contains(BodyId) const;
    bool reserved(unsigned door) const;
};
DoorLeaf leaf(const Vehicle &, unsigned door);
BoardStatus board(Vehicle &, unsigned seat, CharacterCoupling &, const DoorScene &);
DisembarkStatus exit(Vehicle &, unsigned seat, const DoorScene &);
Coverage doors(Vehicle &, const DoorScene &, double dt);
void publishSeats(Vehicle &, VehicleHandle, std::vector<VehicleEvent> &);
void updateGrid(VehicleSnapshot &);
} // namespace omg::physics::vehicle::detail
