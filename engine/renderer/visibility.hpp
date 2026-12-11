#pragma once
#include <cstdint>
#include <glm/glm.hpp>

namespace omg {
struct Bounds {
    glm::vec3 minimum;
    glm::vec3 maximum;
};

// Reject only if all eight corners lie outside a single Vulkan clip plane.
inline bool intersectsFrustum(const Bounds &box, const glm::mat4 &vp) {
    unsigned shared = 0x3f;
    for (int corner = 0; corner < 8; ++corner) {
        glm::vec4 clip = vp * glm::vec4(corner & 1 ? box.maximum.x : box.minimum.x,
                                        corner & 2 ? box.maximum.y : box.minimum.y,
                                        corner & 4 ? box.maximum.z : box.minimum.z, 1.f);
        unsigned outside = 0;
        if (clip.x < -clip.w)
            outside |= 1;
        if (clip.x > clip.w)
            outside |= 2;
        if (clip.y < -clip.w)
            outside |= 4;
        if (clip.y > clip.w)
            outside |= 8;
        if (clip.z < 0.f)
            outside |= 16;
        if (clip.z > clip.w)
            outside |= 32;
        shared &= outside;
    }
    return shared == 0;
}
} // namespace omg
