#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <stdexcept>

namespace omg::highrise::commercial {
enum class Room { Lobby, OfficeOpen, MeetingRoom, Pantry, Cafe, ConvenienceStore };
enum Category {
    WORKSTATION_4X, MEETING_TABLE_6X, RECEPTION_DESK, PANTRY_COUNTER,
    LOUNGE_SOFA, PLANTER, STORAGE_CABINET, CAFE_TABLE
};

// Channel indices are contextual: the retail roles use the same output tensor
// as highrise rooms. PLANTER stays at 5 in all six profiles.
enum RetailCategory {
    COFFEE_BAR_COUNTER = 0, CAFE_TABLE_2X = 1, CAFE_BOOTH_4X = 2, PASTRY_DISPLAY = 3,
    CHECKOUT_COUNTER = 0, GONDOLA_SHELF = 1, DRINK_COOLER_WALL = 2, HOT_FOOD_COUNTER = 3
};

inline constexpr std::size_t slots = 24, categories = 8, features = 17, conditions = 28;
struct Proposal {
    int category{};
    float x{}, y{}, fx{}, fy{}, exists{}; // normalized XY centre, unit front, signed occupancy
};

// Oriented door threshold relative to room centre in half-extents, inward unit vector.
// Use a signed class code: existing highrise roles retain +2 in channels 8..11;
// cafe and convenience store use -2 in 8 and 9 respectively. The active channel
// selects one of the four 4D gates, preserving the original 28-float ABI.
// The condition is the room alone: no fixture locations, initial guesses or site IDs.
[[nodiscard]] inline std::array<float, conditions>
condition(Room type, double width, double depth, double doorX = 0, double doorY = -1,
          double inwardX = 0, double inwardY = 1) {
    const auto id = static_cast<std::size_t>(type);
    if (id >= 6 || !(width > 0 && depth > 0) || !std::isfinite(width + depth) ||
        !(std::abs(doorX) <= 1.001 && std::abs(doorY) <= 1.001) ||
        !(std::abs(inwardX * inwardX + inwardY * inwardY - 1.) < .001))
        throw std::invalid_argument("invalid commercial room or door");
    std::array<float, conditions> c{
        float(width / 12), float(depth / 12), float(doorX), float(doorY), float(inwardX), float(inwardY),
        float(width / depth), float(depth / width)};
    const auto gate = id % 4;
    c[8 + gate] = id < 4 ? 2.f : -2.f;
    std::copy_n(c.begin() + 2, 4, c.begin() + 12 + 4 * gate);
    return c;
}

[[nodiscard]] inline std::array<Proposal, slots> decode(std::span<const float> output) {
    if (output.size() != slots * features)
        throw std::invalid_argument("wrong commercial output shape");
    std::array<Proposal, slots> proposals{};
    for (std::size_t i = 0; i < slots; ++i) {
        const auto s = output.subspan(i * features, features);
        const float len = std::sqrt(s[10] * s[10] + s[11] * s[11]);
        auto &p = proposals[i];
        p.category = static_cast<int>(std::max_element(s.begin(), s.begin() + categories) - s.begin());
        p.x = std::clamp(s[8], -1.f, 1.f);
        p.y = std::clamp(s[9], -1.f, 1.f);
        p.fx = len > 1e-6f ? s[10] / len : 0.f;
        p.fy = len > 1e-6f ? s[11] / len : 1.f;
        p.exists = s[16]; // positive => active, negative => empty
        // Stable and allocation-free descending rank. No STL sort tie-breaking differences.
        for (std::size_t j = i; j && proposals[j].exists > proposals[j - 1].exists; --j)
            std::swap(proposals[j - 1], proposals[j]);
    }
    return proposals;
}
} // namespace omg::highrise::commercial
