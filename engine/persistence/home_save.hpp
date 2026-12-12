#pragma once
#include "engine/settlement/home_state.hpp"
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string_view>

namespace omg::city::home {
struct HomeSave {
  Vec feet{};                       // survey metres
  double yaw{}, pitch{}, seconds{}; // radians and simulation time
  std::map<Id, State> homes;
  Id revision{};       // pass back unchanged between saves
  bool recovered{};    // loaded the previous generation
  Id sourceChecksum{}; // in-memory identity of the generation we read
};
// Return a borrowed plan or nullptr if the building is no longer usable.
using FindPlan = std::function<const Plan *(Id)>;

// A slot reserves the given path and its ".prev" sibling in an existing
// directory. Keep the basename when moving a slot. The basename and world
// key identify both files. Missing slots return nullopt. Incompatible or
// irrecoverable records throw. Validate the restored pose against world
// collision before use.
std::optional<HomeSave> loadHome(const std::filesystem::path &,
                                 std::string_view world, const FindPlan &);
// A stale revision, mismatched content or unrelated file fails closed.
// On durable success, advances revision and clears recovered.
void saveHome(const std::filesystem::path &, std::string_view world,
              const FindPlan &, HomeSave &);
} // namespace omg::city::home
