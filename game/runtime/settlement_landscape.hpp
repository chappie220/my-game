#pragma once
#include "engine/renderer/render_world.hpp"
#include "engine/settlement/stream.hpp"
#include <optional>

namespace omg::city {
glm::vec3 landColor(const Ground &g);
glm::vec3 districtTint(Form);
struct CropRows {
  Point axis;
  double pitch;
  glm::vec3 tint;
};
CropRows cropRows(const Grid &, const Field &);
std::shared_ptr<Mesh> farmMesh(const Snapshot &);
bool onField(const Snapshot &, Point);
std::shared_ptr<Mesh> surveySurface(const Snapshot &);
void surfaceLots(Mesh &, const Snapshot &, bool parcels, bool footprints);
struct Planting {
  struct Tree {
    glm::mat4 transform;
    bool palm;
    unsigned variant;
  };
  void draw(Frame &) const;
  std::vector<Tree> trees;
};
Planting plantStreets(const Snapshot &, std::optional<Id> place = {});
} // namespace omg::city
