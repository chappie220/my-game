#pragma once
#include <filesystem>
#include <random>
#include <string>

inline std::filesystem::path captureDirectory(const std::string &prefix) {
    std::random_device random;
    for (;;) {
        auto path = std::filesystem::temp_directory_path() / (prefix + std::to_string(random()));
        if (std::filesystem::create_directory(path)) return path;
    }
}
