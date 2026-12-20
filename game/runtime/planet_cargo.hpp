#pragma once
#include "engine/physics/sphere_island.hpp"
#include "engine/renderer/frame.hpp"
#include <array>
#include <string_view>

namespace omg::planet {
inline constexpr std::array<glm::vec3, 2> crateHalf{{{.46f, .55f, .49f}, {.34f, .43f, .33f}}};
// Physics box local X is forward, local Y left, local Z up.
void drawCargo(Frame &, unsigned index, const physics::Pose &, glm::dvec3 eye);
std::shared_ptr<const Overlay> surfaceHud(std::string_view state, bool third, unsigned paceCm, unsigned w, unsigned h);
} // namespace omg::planet
