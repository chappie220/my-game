#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/vec3.hpp>
#include <stdexcept>

namespace omg {
struct RegionPosition {
    glm::vec<3, std::int64_t> region;
    glm::dvec3 offset;
};

inline RegionPosition splitPosition(glm::dvec3 position, double cellSize) {
    if (!std::isfinite(cellSize) || cellSize <= 0)
        throw std::invalid_argument("invalid cell size");
    RegionPosition result{};
    for (int axis = 0; axis < 3; ++axis) {
        const long double coordinate = position[axis];
        const long double width = cellSize;
        auto cell = std::floor(coordinate / width);
        // A quotient just below a boundary can round up to an integer.
        // Fused subtraction determines the side without rounding cell * width.
        if (std::isfinite(cell) && std::fma(-cell, width, coordinate) < 0)
            --cell;
        if (!(cell >= -0x1p63 && cell < 0x1p63))
            throw std::out_of_range("region coordinate");
        result.region[axis] = static_cast<std::int64_t>(cell);
        double offset = std::fmod(position[axis], cellSize);
        if (offset < 0)
            offset += cellSize;
        result.offset[axis] = std::min(offset, std::nextafter(cellSize, 0.0));
    }
    return result;
}
} // namespace omg
