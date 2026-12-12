#pragma once
#include "engine/renderer/render_world.hpp"
#include "engine/settlement/stream.hpp"

namespace omg::city {
glm::vec3 landColor(const Ground &g);
glm::vec3 districtTint(Form);
bool onField(const Snapshot &, Point);
void surfaceLots(Mesh &, const Snapshot &, bool parcels, bool footprints);
struct Planting {
  struct Tree {
    glm::mat4 transform;
    bool palm;
  };
  Geometry crown, palm;
  std::vector<Tree> trees;
};
Planting plantStreets(const Snapshot &);
} // namespace omg::city
