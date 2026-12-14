#pragma once
#include "r2/sdf_dc.hpp"
#include <array>
#include <vector>

namespace omg::home::geo {
inline constexpr double clear_height = 2.85, story = 3.05, inner = .15, outer = .20;
inline constexpr double stair_width = 2.4, stair_depth = 3.2, landing = 1.20;
struct P {
    double x{}, y{};
};
struct Rect {
    double x0{}, y0{}, x1{}, y1{};
    double width() const { return x1 - x0; }
    double depth() const { return y1 - y0; }
    P center() const { return {(x0 + x1) * .5, (y0 + y1) * .5}; }
    bool has(P p, double e = 0) const {
        return p.x >= x0 + e && p.x <= x1 - e && p.y >= y0 + e && p.y <= y1 - e;
    }
};
struct Opening {
    double center{}, w{}, bottom{}, top{};
    bool glass{}, exterior{};
};
struct Wall {
    bool axis_x{};
    double pos{}, lo{}, hi{}, thickness{};
    int level{};
    std::vector<Opening> holes;
};
struct Stair {
    P center, n;
};
struct Step {
    Rect tread;
    double z;
};
Rect stair_rect(Stair);
std::array<Rect, 2> approaches(Stair);
std::array<Step, 19> treads(Stair);
std::vector<Rect> slab_pieces(Rect envelope, Rect hole);
std::vector<Rect> partition_pieces(const Wall &, double z_begin, double z_end);
sdf::Field site(Rect ground, P approach, P entry);
void verify_stair(Stair, Rect upper);
Rect transform(Stair, double u0, double v0, double u1, double v1);
Rect bar(bool axisX, double pos, double a, double b, double t);
} // namespace omg::home::geo
