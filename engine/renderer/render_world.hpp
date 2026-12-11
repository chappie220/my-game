#pragma once
#include "engine/renderer/frame.hpp"
#include <span>

namespace omg {
struct Geometry {
    std::shared_ptr<const Mesh> mesh, distant;
    float switchDistance{20};

    const auto &select(float distance) const {
        return distant && distance >= switchDistance ? distant : mesh;
    }
};

inline void submitInstance(Frame &frame, const Geometry &geometry, glm::mat4 model,
                           std::span<const Material> materials, bool caster = true) {
    const float det = glm::determinant(glm::mat3(model));
    if (!std::isfinite(det) || det == 0)
        throw std::invalid_argument("singular model transform");
    const auto &mesh = geometry.select(glm::length(glm::vec3(model[3]) - frame.eyeWorld));
    if (!mesh || mesh->subsets.empty())
        throw std::invalid_argument("missing mesh or subsets");
    const bool visible = intersectsFrustum(mesh->bounds, frame.viewProjection * model);
    const bool casts =
        caster && frame.shadows && intersectsFrustum(mesh->bounds, frame.light.shadowViewProjection * model);
    if (visible)
        ++frame.visible;
    else
        ++frame.culled;
    if (!visible && !casts)
        return;
    for (const auto &part : mesh->subsets) {
        if (part.materialSlot >= materials.size())
            throw std::out_of_range("missing material slot");
        const auto &material = materials[part.materialSlot];
        material.validate();
        frame.draws.push_back({mesh, part.first, part.count, visible, casts, model, material});
    }
}
} // namespace omg
