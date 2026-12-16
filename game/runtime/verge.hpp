#pragma once
#include "game/runtime/settlement_landscape.hpp"

namespace omg::city {
// XY projection of the finished pavement, with terrain heights taken from
// the same two triangles per cell that are submitted to the GPU.
class Verge {
    unsigned side_;
    float extent_;
    std::vector<float> clearance_;
    std::vector<float> canopy_;

  public:
    Verge(const Snapshot &, const Mesh &paths, Mesh &terrain, const Planting &);
    void draw(Frame &, const Mesh &terrain, Id seed) const;
};
} // namespace omg::city
