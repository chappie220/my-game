#include "game/vehicles/vehicle_presentation.hpp"
#include <glm/gtc/matrix_transform.hpp>

namespace omg::vehicles {
SeatedDriver::SeatedDriver(character::Model &model, const character::Profile &profile) {
    const auto pelvis = model.legs(profile)[0].pelvis;
    const auto rig = model.joints(profile, {.seated = true});
    if (rig.size() != joints.size())
        throw std::invalid_argument("vehicle needs a 45-joint driver");
    std::ranges::copy(rig, joints.begin());
    const auto hip = glm::vec3(joints[0] * glm::vec4(-pelvis.x, pelvis.z, pelvis.y, 1));
    // +Y on the avatar faces +X in the cabin, preserving a right-handed basis.
    const glm::mat4 axes{{0, -1, 0, 0}, {1, 0, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    hipFromModel = glm::translate(axes, -hip);
}
} // namespace omg::vehicles
