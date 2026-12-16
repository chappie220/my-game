#pragma once
#include "engine/environment/diffusion_nature.hpp"
#include "engine/renderer/render_world.hpp"
#include <map>

namespace omg::env {
using NatureCounts = std::array<unsigned, 7>;
class Foliage {
    // Scoped to one planet session; each entry represents one ecological cell.
    struct Cached;
    std::map<planet::Tile, std::shared_ptr<const Cached>> cache_;
    uint64_t hour_{};

  public:
    static const Geometry &geometry(Element);
    static void batch(std::vector<Draw> &, const std::shared_ptr<const Mesh> &,
                      std::vector<glm::mat4>, bool seen, bool shadow, Stage = Stage::mature);
    static void grove(Frame &, const Geometry &, std::span<const glm::mat4>);
    NatureCounts draw(Frame &, const World &, const planet::Definition &, std::span<const planet::Lease>, D eye,
              TaskSystem &, glm::mat4 planetToScene, std::span<const glm::dvec4> reserves);
};
} // namespace omg::env
