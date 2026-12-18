#pragma once

#include "engine/environment/indoor.hpp"
#include "engine/environment/weather_evolution.hpp"
#include "engine/persistence/planet_state.hpp"
#include "game/character/creator.hpp"
#include "game/quests/quest_manager.hpp"
#include "game/vehicles/vehicles.hpp"
#include "engine/persistence/industrial_state.hpp"
#include <array>
#include <vector>

namespace omg::planet {
struct SavedDoor {
    double progress{}, target{};
    bool locked{};
    bool operator==(const SavedDoor &) const = default;
};

struct DistrictState {
    std::uint64_t place{}, layout{};
    glm::dvec3 surveyUp{}, feet{}, facing{};
    std::array<vehicles::Vehicle, 2> cars{};
    std::optional<unsigned> driving;
    bool carThird{true};
    std::optional<std::uint64_t> building;
    unsigned floor{};
    std::optional<env::Room> air;
    std::vector<env::Room> rooms;
    std::vector<SavedDoor> doors;
    double deadbolt{}; // Surveyed entrance extension. The first door stores its target.
    std::vector<double> windows;
};

struct WorldSave {
    Expedition expedition;
    double hour{}, pitch{};
    bool grounded{};
    character::Profile profile;
    quests::Snapshot quests;
    bool thirdPerson{};
    std::optional<DistrictState> district;
    std::optional<env::WeatherEvolutionState> weather;
    std::optional<IndustrialState> industrial;
    // Opaque generation token for stale-writer detection, including rollback.
    std::uint64_t sourceChecksum{};
    bool recovered{};
};

// Preserve the returned generation token when updating the slot. Only a
// completely absent slot returns nullopt. Incompatible slots throw.
std::optional<WorldSave> loadWorld(const std::filesystem::path &, const Definition &);
void saveWorld(const std::filesystem::path &, const Definition &, WorldSave &);
} // namespace omg::planet
