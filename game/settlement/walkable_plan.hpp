#pragma once

#include "engine/settlement/road_design.hpp"
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace omg::settlement::walkable {
enum class Kind { HillsideHouse, HighRise, Cafe, Store, MixedUse };
struct Point { double x{}, y{}, z{}; };
inline constexpr std::array<Point,3> parkingBays{{{-31,-2.95},{12,3.02},{26,-2.85}}};
inline constexpr double bayHalfLength=2.45;
// Reserve the full crossing and both stop lines in either road mesh.
inline constexpr double crossingWest=-5.55, crossingEast=-1.95;
using city::stopGap;
using city::stopThickness;
inline constexpr double stopWest=crossingWest-stopGap-stopThickness;
inline constexpr double stopEast=crossingEast+stopGap+stopThickness;
struct Rect { double x0{}, y0{}, x1{}, y1{}; };
struct Parcel {
    std::uint64_t id{}, seed{};
    Kind kind{};
    int floors{};
    std::string_view style;
    Point origin, approach;
    double yaw{};
    Rect footprint;
};
struct Road { Point a,b; double halfWidth{}, sidewalkWidth{}; };
struct Plan { std::vector<Parcel> parcels; std::vector<Road> roads; Point spawn; };
Rect forecourt(const Plan&,const Parcel&);
Plan plan(std::uint64_t seed);
} // namespace omg::settlement::walkable
