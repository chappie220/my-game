#pragma once

#include "engine/highrise/commercial.hpp"
#include "game/highrise/scene.hpp"

namespace omg::shop {
enum class Type { Cafe, Store };
using highrise::Box;
using highrise::Point;
using highrise::Prop;
using highrise::commercial::Proposal;
inline constexpr double halfWidth=4.8, halfDepth=3.9, eave=3.52, deckTop=3.60;
inline constexpr double entryX=-.60, entryY=-3.90, entryWidth=1.45;
inline constexpr double innerX=4.62, frontY=-3.79, rearY=3.72;
inline constexpr double backroomX=2.30, backroomY=2.06, backdoorX=3.46;
inline constexpr double backdoorWidth=.95;

struct Rect { double x0,y0,x1,y1; };
struct Layout {
    std::vector<Prop> props;
    std::vector<Rect> clear; // solid-free waiting zones and full aisle segments
    std::vector<Point> reach; // walk targets on floor before physical furniture
    void put(const char *asset,double x,double y,double w,double d,double h,double yaw=0.,
             double base=0.,bool solid=true);
};

void furnishCafe(Layout &,std::span<const Proposal>);
void furnishStore(Layout &,std::span<const Proposal>);

struct UpperSocket {
    Point pivot; // world-space centre of the upper plate, underside of future storey
    double width, depth; // canonical plan dimensions; orientation is the same as the frontage
    int frontageSide;
};
struct Shop {
    highrise::Scene scene;
    UpperSocket upper{};
    std::vector<Rect> clear;
    std::vector<Point> reach;
};
Shop generate(Type,std::uint64_t seed,const std::filesystem::path &assets,
              const std::filesystem::path &commercialWeights={},int frontageSide=0);
void validate(const Shop &);
} // namespace omg::shop
