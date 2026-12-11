#pragma once

#include <filesystem>

namespace omg {
struct RuntimeConfig {
    unsigned frames{}, fps{};
    double timeScale{1.0};
    bool paused{}, orthographic{}, triangle{}, validation{}, checkWindow{}, shadows{true};
    std::filesystem::path capture, profile;
};
void runRuntime(const RuntimeConfig &config);
} // namespace omg
