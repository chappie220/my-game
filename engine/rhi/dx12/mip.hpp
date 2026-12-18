#pragma once
#include "engine/renderer/texture.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace omg::dx {
// Material sheets are immutable. Filter once on first residency, before copying
// to the write-combined upload heap. Float sources are already linear.
inline TextureImage downsample(const TextureImage &src) {
    TextureImage dst{std::max(1u, src.width / 2), std::max(1u, src.height / 2), src.srgb, src.clamp};
    const auto count = size_t(dst.width) * dst.height * 4;
    if (src.floating()) dst.rgba32f.resize(count);
    else dst.rgba.resize(count);
    static const auto linear = [] {
        std::array<float, 256> table{};
        for (int i = 0; i < 256; ++i) {
            float c = i / 255.f;
            table[i] = c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
        }
        return table;
    }();
    for (unsigned y = 0; y < dst.height; ++y) {
        const auto y0 = y * src.height / dst.height, y1 = (y + 1) * src.height / dst.height;
        for (unsigned x = 0; x < dst.width; ++x) {
            const auto x0 = x * src.width / dst.width, x1 = (x + 1) * src.width / dst.width;
            const auto offset = 4 * (y * dst.width + x);
            for (unsigned k = 0; k < 4; ++k) {
                const bool gamma = src.srgb && !src.floating() && k < 3;
                float sum{};
                for (auto j = y0; j < y1; ++j)
                    for (auto i = x0; i < x1; ++i) {
                        auto index = 4 * (j * src.width + i) + k;
                        sum += src.floating() ? src.rgba32f[index] :
                               gamma ? linear[src.rgba[index]] : float(src.rgba[index]);
                    }
                float c = sum / float((y1 - y0) * (x1 - x0));
                if (src.floating()) dst.rgba32f[offset + k] = c;
                else {
                    if (gamma)
                        c = 255.f * (c <= .0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.f / 2.4f) - .055f);
                    dst.rgba[offset + k] = static_cast<std::uint8_t>(std::round(c));
                }
            }
        }
    }
    return dst;
}
} // namespace omg::dx
