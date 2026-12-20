#pragma once

#include "engine/resources/gltf_character.hpp"
#include "game/character/creator.hpp"

namespace omg::character {
struct BindLeg {
    glm::vec3 hip, knee, ankle, pelvis;
};
using BindLegs = std::array<BindLeg,2>;
// The session owns the immutable asset and a reusable palette workspace.
animation::MotionBank defaultMotions();
class Model {
public:
    explicit Model(const std::filesystem::path& overridePath = {});
    // Z-up, relative to the simulation sole plane. Bake once per appearance.
    std::vector<Part> bind(const Profile&) const;
    // The returned span is valid until the next palette update.
    std::span<const glm::mat4> joints(const Profile&, const Pose&);
    animation::MotionBank motions() const;
    animation::MotionBank reloadMotions();
    BindLegs legs(const Profile&) const;
    std::vector<Part> evaluate(const Profile& profile, Pose pose = {}) const;
private:
    GltfCharacter asset;
    std::optional<Profile> rigProfile;
    std::vector<glm::vec3> rigOrigins;
    std::vector<glm::mat4> matrices, inverseBind;
    std::optional<animation::MotionBank> bank;
};
} // namespace omg::character
