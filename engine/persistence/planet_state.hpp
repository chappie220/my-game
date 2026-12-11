#pragma once
#include "engine/planet/types.hpp"
#include <filesystem>
#include <map>
#include <optional>

namespace omg::planet {
struct Expedition {
    uint64_t revision{};
    glm::dvec3 up{1, 0, 0};
    double heading{}, altitude{1.75};
    std::map<Tile, uint64_t> visits;
};
// One writer per slot. Reconstruct immutable terrain from the definition.
std::optional<Expedition> restore(const std::filesystem::path &, const Definition &);
void checkpoint(const std::filesystem::path &, const Definition &, Expedition &);
} // namespace omg::planet
