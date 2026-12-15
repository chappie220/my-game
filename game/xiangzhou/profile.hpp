#pragma once
#include "game/quests/quest_manager.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>

namespace omg::xiangzhou {
struct Profile {
    std::array<int,12> appearance{};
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
};
}
