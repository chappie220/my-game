#pragma once

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace omg {
// Publish a tightly packed RGBA8 snapshot through shared_ptr<const TextureImage>.
struct TextureImage {
    std::uint32_t width{}, height{};
    bool srgb{};
    bool clamp{}; // false repeats, true clamps to the edge
    std::vector<std::uint8_t> rgba;

    void validate() const {
        const auto pixels = std::uint64_t{width} * height;
        if (!pixels || pixels > std::numeric_limits<std::size_t>::max() / 4 || rgba.size() != pixels * 4)
            throw std::invalid_argument("invalid RGBA8 texture dimensions or byte count");
    }
};
} // namespace omg
