#pragma once
#include "engine/settlement/model.hpp"
#include <string_view>

namespace omg::city {
enum class Program { house, shop, apartment, office, factory, civic };
struct Lettering {
    std::u32string_view text;
    glm::vec3 color;
};
struct CityStyle {
    Id key;
    unsigned wall, podium, roof; // Planet scan slots, shared with the atlas.
    glm::vec3 tint;
    double bay;
    unsigned rhythm, balcony, crown;
};

// A distinct material vocabulary per building use, independent of page order.
inline CityStyle cityStyle(Id place, Id building, Program use) {
    const auto key = derive(place, 1273, building);
    struct Family {
        unsigned wall[6];
        double bay;
    };
    constexpr Family palette[]{
        {{3, 7, 8, 7, 4, 8}, 2.76}, {{3, 4, 6, 7, 8, 5}, 2.19},
        {{3, 4, 5, 7, 7, 3}, 3.73}, {{6, 5, 9, 4, 5, 7}, 2.35},
        {{4, 5, 9, 3, 4, 9}, 4.08}, {{6, 5, 3, 7, 4, 6}, 3.01}};
    auto family = palette[unsigned(use)];
    const unsigned wall = family.wall[key % 6];
    const unsigned podium = wall == 6 ? 5u : ((key >> 4) & 1 ? 6u : 4u);
    const float warmth = float((key >> 8) & 255) / 255.f;
    const auto tint = glm::mix(glm::vec3(.76f,.84f,.9f),glm::vec3(1.f,.88f,.73f),warmth);
    return {key, wall, podium, use == Program::house ? 11u : 10u, tint,
            family.bay*(.81+.065*((key >> 16) % 7)),
            unsigned(key >> 24) % 4, unsigned(key >> 30) % 4, unsigned(key >> 36) % 4};
}
} // namespace omg::city
