#pragma once

#include "engine/physics/character_locomotion.hpp"
#include "engine/physics/character_motor.hpp"

namespace omg::physics::character_detail {
using Plan = std::variant<Traversal, ClimbRejection>;
Trial<Plan> detect(const Motor &, V start, V direction, const LocomotionConfig &, bool fromWater);

struct Progress {
    Update motion;
    Action action;
    std::optional<ClimbRejection> reason;
};
Trial<Progress> follow(const Motor &, CharacterPose, Traversal &, float speed);
} // namespace omg::physics::character_detail
