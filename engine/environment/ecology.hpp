#pragma once
#include "engine/environment/fields.hpp"
#include <string_view>
namespace omg::env {
enum class Stage { seedling, vigorous, mature, wilting, dormant, autumn, dead };
enum class Zone { polar, boreal, temperate, tropical };
struct Species {
    std::string_view name;
    double optimum, width, water, light, altitude, richness, rate;
};
inline constexpr std::array<Species, 7> species{{{"tree", 290, 17, .53, .32, 3100, .5, .007},
                                                 {"shrub", 295, 20, .25, .55, 4000, .22, .016},
                                                 {"grass", 292, 22, .36, .52, 4100, .18, .034},
                                                 {"flower", 296, 14, .52, .64, 3200, .62, .032},
                                                 {"fern", 294, 12, .79, .24, 2400, .55, .019},
                                                 {"moss", 281, 19, .86, .16, 4200, .18, .024},
                                                 {"groundcover", 285, 17, .4, .46, 5200, .24, .025}}};
inline constexpr std::array<std::string_view, 11> biomes{
    "rainforest", "temperate", "boreal",        "grassland", "savanna", "desert",
    "tundra",     "alpine",    "mediterranean", "wetland",   "ice"};
struct Plant {
    double biomass = .08, suitability{}, stress{};
    Stage stage = Stage::seedling;
};
struct Community {
    std::array<Plant, species.size()> plants{};
    std::array<double, biomes.size()> weights{};
    double mean{}, warm{}, cold{}, rain{}, summerRain{}, winterRain{}, sun{}, growingLight{}, dailyK{},
        dailyRain{}, dailySun{};
    unsigned days{}, dominant{}, best{};
    Zone zone{};
};
void ecology(Cell &, Community &, uint64_t hour);
} // namespace omg::env
