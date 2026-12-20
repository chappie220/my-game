#pragma once
#include "engine/environment/diffusion_nature.hpp"

namespace omg::env {
struct Tuft {
    D position;
    glm::vec3 normal;
    float yaw, size;
    unsigned variant;
    bool operator==(const Tuft &) const = default;
};
std::vector<Tuft> groundCover(const planet::Definition &, const planet::Terrain &, const Local &,
                              std::span<const Specimen> neighbors);
} // namespace omg::env
