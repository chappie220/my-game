#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace omg {
struct RuntimeConfig {
    bool planet{}, tileDebug{}, environment{};
    unsigned weatherHours{30},weatherSpeed{1};
    std::filesystem::path environmentLog;
    std::string site{"globe"}, route{"fixed"};
    std::uint64_t seed{74821};
    std::filesystem::path worldState, tileLog, planetStats;
    unsigned frames{}, fps{}, objects{12}, lights{2};
    bool visibilityTest{}, materialTest{}, farOrigin{}, moveCamera{}, stressResources{};
    double timeScale{1.0};
    bool paused{}, orthographic{}, triangle{}, validation{}, checkWindow{}, shadows{true};
    std::filesystem::path capture, profile, graph;
};
void runRuntime(const RuntimeConfig &config);
} // namespace omg
