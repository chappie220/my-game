#pragma once
#include "engine/environment/world.hpp"
#include "engine/renderer/render_world.hpp"

namespace omg::env {
class Foliage {
    std::array<Geometry, species.size()> geometry_;

  public:
    Foliage();
    const Geometry &tree() const { return geometry_[0]; }
    void draw(Frame &, const World &, const planet::Definition &, std::span<const planet::Lease>, D eye);
};
} // namespace omg::env
