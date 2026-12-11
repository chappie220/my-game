#pragma once
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_error.h>
#include <filesystem>
#include <stdexcept>

namespace omg {
inline std::filesystem::path assetPath(const std::filesystem::path& relative) {
    const char* base = SDL_GetBasePath();
    if (!base) throw std::runtime_error(SDL_GetError());
    return std::filesystem::path(base) / relative;
}
}
