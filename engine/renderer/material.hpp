#pragma once

#include <cmath>
#include <glm/glm.hpp>
#include <stdexcept>

namespace omg {
// Instance of the shared metallic-roughness shader. Colors are linear.
// The weights select the shared sRGB tile and tangent-space normal textures.
struct Material {
    glm::vec3 baseColor{1}, emissive{};
    float metallic{}, roughness{.5f}, ao{1}, normalScale{}, albedoWeight{};

    // Fitted glazing is submitted after opaque geometry and never writes depth.
    enum class Model { Standard, Interior, Glass };
    Model model{};

    void validate() const {
        for (float x : {baseColor.x, baseColor.y, baseColor.z, metallic, roughness, ao, albedoWeight})
            if (!(x >= 0 && x <= 1))
                throw std::invalid_argument("material parameter outside [0,1]");
        for (float x : {emissive.x, emissive.y, emissive.z, normalScale})
            if (!(x >= 0 && std::isfinite(x)))
                throw std::invalid_argument("invalid emissive or normal scale");
    }
};
} // namespace omg
