#pragma once
#include "engine/renderer/frame.hpp"
#include "game/character/model.hpp"
#include "game/vehicles/vehicles.hpp"
#include "game/settlement/xiangzhou_site.hpp"
#include <span>
#include <string>
#include <string_view>

namespace omg::city::home::hud { class Font; }
namespace omg::xiangzhou {
struct AvatarPart {
    std::shared_ptr<const Mesh> mesh;
    Material material;
    bool strands;
};
struct AvatarMeshes {
    std::vector<AvatarPart> parts;
    float eyeZ{}, crown{};
};
AvatarMeshes avatar(const character::Model&,const character::Profile&,character::Pose={});
struct CarPart {
    std::shared_ptr<const Mesh> mesh;
    Material material;
    bool glazing;
};
struct CarMeshes {
    std::vector<CarPart> parts;
    glm::vec3 driverEye;
};
CarMeshes car(vehicles::Model);
std::shared_ptr<const Mesh> coast(const settlement::walkable::XiangzhouSite&);
std::shared_ptr<Overlay> panel(city::home::hud::Font&,unsigned width,unsigned height,std::span<const std::string> lines,
                               std::span<const std::string> secondary={});
std::shared_ptr<Overlay> creatorPanel(city::home::hud::Font&,unsigned width,unsigned height,
                                      const character::Profile&,character::Field,std::string_view camera);
}
