#pragma once

#include "engine/renderer/mesh.hpp"
#include "game/hillside/scene.hpp"
#include <string_view>

namespace omg::hillside {
enum class StylePack { UrbanModern, RuralCabin, CoastalVilla };
enum class FlexRoomPreset { Study, HomeGym, Storage, Lounge };

struct Surface {
  glm::vec3 color; // Linear RGB.
  glm::vec2 metalRough; // Metric home::Finish tag and roughness.
};

StylePack parseStyle(std::string_view name);
FlexRoomPreset preset(std::uint64_t seed, std::uint32_t room);
Surface surface(StylePack, std::string_view material);

// Apply once to the authoritative projected scene before constructing motion.
// The same seed and model outputs can be re-used across palettes.
void dress(SceneData &, StylePack);

// Use the shared Interior material pipeline. Props are in metres relative to
// box.center; apply only the instance yaw around +Z, then its translation.
// Facade fittings are in world metres. The slab and walls stay in scene.shell.
Mesh propMesh(StylePack, const Prop &);
Mesh facadeMesh(StylePack, const SceneData &);
} // namespace omg::hillside
