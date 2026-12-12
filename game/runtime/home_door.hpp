#pragma once

#include "engine/settlement/furnishing.hpp"
#include <glm/mat4x4.hpp>

namespace omg::city::home {
struct DoorLeaf {
  Mesh panel, levers, latch, glass, thumbturn, deadbolt;
};
struct DoorPose {
  glm::mat4 panel, levers, latch, thumbturn, deadbolt;
};
DoorLeaf buildDoor(const Door &, Id design, Use use);
DoorPose doorPose(const Door &, double progress, double deadbolt = 0.,
                  double rattle = 0.);
void doorFrame(Mesh &trim, Mesh &glass, const Door &, double wallThickness,
               const Building &);
} // namespace omg::city::home
