#pragma once

#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

namespace omg {
// A shared immutable sheet owns exactly one tightly packed RGBA array.
struct TextureImage {
    std::uint32_t width{}, height{};
    bool srgb{}; // Source encoding. Float RGB has already been linearized.
    bool clamp{}; // false repeats, true clamps to the edge
    std::vector<std::uint8_t> rgba;
    std::vector<float> rgba32f{};

    bool floating() const { return !rgba32f.empty(); }
    std::span<const std::byte> bytes() const {
        return floating() ? std::as_bytes(std::span{rgba32f}) : std::as_bytes(std::span{rgba});
    }
    void validate() const {
        const auto pixels = std::uint64_t{width} * height;
        const auto stride = floating() ? 4 * sizeof(float) : 4;
        if (!pixels || pixels > std::numeric_limits<std::size_t>::max() / stride ||
            rgba.empty() == rgba32f.empty() || bytes().size() != pixels * stride)
            throw std::invalid_argument("invalid RGBA texture storage or dimensions");
    }
};
} // namespace omg
