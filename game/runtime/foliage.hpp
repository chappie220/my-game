#pragma once
#include "engine/environment/diffusion_nature.hpp"
#include "engine/renderer/render_world.hpp"
#include <map>
#include <functional>

namespace omg::env {
float canopyDensity(double distance);
glm::mat4 specimenModel(const Specimen &, D eye, float growth);
using NatureCounts = std::array<unsigned, 7>;
class Foliage {
    // Scoped to one planet session; each entry represents one ecological cell.
    struct Cached;
    std::map<planet::Tile, std::shared_ptr<const Cached>> cache_;
    std::shared_ptr<const World> habitat_;

  public:
    std::function<bool(D,double)> roadReserve;
    static const Geometry &geometry(Element, unsigned variant = 0);
    static void batch(std::vector<Draw> &, const std::shared_ptr<const Mesh> &,
                      std::vector<glm::mat4>, bool seen, bool shadow, Stage = Stage::mature,
                      glm::vec3 tint = glm::vec3(1), bool mossy = false);
    static void grove(Frame &, const Geometry &, std::span<const glm::mat4>);
    NatureCounts draw(Frame &, const World &, const planet::Definition &, std::span<const planet::Lease>, D eye,
              TaskSystem &, glm::mat4 planetToScene, std::span<const glm::dvec4> reserves);
};
} // namespace omg::env
