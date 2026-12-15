#pragma once

#include "engine/resources/gltf_character.hpp"
#include "game/character/creator.hpp"

namespace omg::character {
// An immutable model belongs to one play session. Pose changes reuse its maps.
class Model {
public:
    explicit Model(const std::filesystem::path& overridePath = {});
    std::vector<Part> evaluate(const Profile& profile, Pose pose = {}) const;
private:
    GltfCharacter asset;
};
} // namespace omg::character
