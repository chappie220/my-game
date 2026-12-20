#include "game/vehicles/vehicle_presentation.hpp"
#include <glm/gtc/matrix_transform.hpp>

namespace omg::vehicles {
SeatedDriver::SeatedDriver(character::Model &model, const character::Profile &profile) {
    const auto legs = model.legs(profile);
    const auto pelvis = legs[0].pelvis;
    const auto rig = model.joints(profile, {.seated = true});
    if (rig.size() != joints.size())
        throw std::invalid_argument("vehicle needs a 45-joint driver");
    std::ranges::copy(rig, joints.begin());
    const auto hip = glm::vec3(joints[0] * glm::vec4(-pelvis.x, pelvis.z, pelvis.y, 1));
    // +Y on the avatar faces +X in the cabin, preserving a right-handed basis.
    const glm::mat4 axes{{0, -1, 0, 0}, {1, 0, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    hipFromModel = glm::translate(axes, -hip);
    // Raise the knee of a long-legged driver about the true femur head.
    // Translate shin and foot by the resulting knee delta, preserving
    // segment lengths, shoe attitude and the authored pelvis position.
    for (unsigned i = 0; i < legs.size(); ++i) {
        const unsigned thigh = 5 + i * 5;
        auto joint = [&](unsigned k, glm::vec3 p) {
            return glm::vec3(joints[k] * glm::vec4(-p.x, p.z, p.y, 1));
        };
        const auto socket = joint(thigh, legs[i].hip);
        const auto knee = joint(thigh + 1, legs[i].knee);
        const auto ankle = joint(thigh + 2, legs[i].ankle);
        // The shortest footwell is 545 mm below the hip. Reserve 115 mm
        // from the ankle to the outsole, including shoe and skin clearance.
        const float lift = hip.z - .430f - ankle.z;
        if (lift <= 0)
            continue;
        const auto segment = knee - socket;
        const float radius = std::hypot(segment.y, segment.z);
        if (!(radius > std::abs(segment.z + lift)))
            throw std::invalid_argument("leg cannot reach footwell");
        const float angle = std::asin((segment.z + lift) / radius) - std::atan2(segment.z, segment.y);
        const auto rotation = glm::rotate(glm::mat4(1), angle, glm::vec3(1, 0, 0));
        const auto delta = glm::mat3(rotation) * segment - segment;
        joints[thigh] =
            glm::translate(glm::translate(glm::mat4(1), socket) * rotation, -socket) * joints[thigh];
        for (auto j : {thigh + 1, thigh + 2})
            joints[j] = glm::translate(glm::mat4(1), delta) * joints[j];
    }
}
} // namespace omg::vehicles
