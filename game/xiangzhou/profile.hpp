#pragma once
#include "game/character/creator.hpp"
#include "game/quests/quest_manager.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace omg::xiangzhou {
struct Profile {
    std::array<int, static_cast<unsigned>(character::Field::count)> appearance{};
    quests::Snapshot quests{};
    bool thirdPerson{};
    bool operator==(const Profile&) const=default;
};
// Separate, world-keyed save format. Older survey-home slots cannot be
// overwritten by this mode. Empty path means an in-memory session.
class ProfileSlot {
public:
    ProfileSlot(std::filesystem::path, std::uint64_t seed);
    Profile load(Profile fallback={}) const;
    void save(const Profile&);
private:
    std::filesystem::path path_;
    std::uint64_t key_;
    std::string revision_;
    std::optional<Profile> cached_;
};
}
