#pragma once

#include "engine/renderer/material.hpp"
#include "engine/renderer/mesh.hpp"
#include "engine/environment/diffusion_nature.hpp"

namespace omg::env {
// Subset material slots are shared between both LODs and all habitats.
enum class Surface : unsigned {
    coniferBark, deciduousBark, pine, broadleaf, sprig, frond, grass, granite, coastal, decay, rings, count
};
std::shared_ptr<const Mesh> sedgeMesh(unsigned variant = 0, bool fine = true);
// Y-up, 6.4 m tall with a 2.4 m crown radius before instance scaling.
std::shared_ptr<const Mesh> streetTreeMesh();
Material natureMaterial(Surface);
std::shared_ptr<const Mesh> natureMesh(Element, bool fine, unsigned variant = 0);
} // namespace omg::env
