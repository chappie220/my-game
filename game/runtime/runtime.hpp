#pragma once

#include <filesystem>

namespace omg {
struct RuntimeConfig {
    unsigned frames{}, fps{}, objects{12}, lights{2};
    bool visibilityTest{}, materialTest{}, farOrigin{}, moveCamera{}, stressResources{};
    double timeScale{1.0};
    bool paused{}, orthographic{}, triangle{}, validation{}, checkWindow{}, shadows{true};
    std::filesystem::path capture, profile, graph;
};
void runRuntime(const RuntimeConfig &config);
} // namespace omg
