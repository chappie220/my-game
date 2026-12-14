#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace omg::settlement::walkable {
enum class Kind { HillsideHouse, HighRise, Cafe, Store, MixedUse };
struct Point { double x{}, y{}, z{}; };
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
Plan plan(std::uint64_t seed);
} // namespace omg::settlement::walkable
