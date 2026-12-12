#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace omg {
// Immutable, sparse 2D patches. Straight-alpha sRGB pixels, R in low byte.
// Top-left framebuffer origin. Patches are composited in submission order.
struct Overlay {
  struct Patch {
    std::uint32_t x{}, y{}, width{}, height{};
    std::vector<std::uint32_t> pixels;
  };
  std::vector<Patch> patches;
  static constexpr std::size_t maxPixels = 4 * 1024 * 1024;
};
} // namespace omg
