#pragma once
#include "engine/renderer/frame.hpp"
#include "game/character/creator.hpp"
#include "game/vehicles/vehicles.hpp"
#include "game/settlement/xiangzhou_site.hpp"
#include <span>
#include <string>

namespace omg::xiangzhou {
std::shared_ptr<const Mesh> avatar(const character::Profile&, character::Pose={});
struct CarMeshes { std::shared_ptr<const Mesh> body, glass; };
CarMeshes car(vehicles::Model);
std::shared_ptr<const Mesh> coast(const settlement::walkable::XiangzhouSite&);
std::shared_ptr<Overlay> panel(unsigned width,unsigned height,std::span<const std::string> lines,
                               std::span<const std::string> secondary={},bool menu=false);
}
