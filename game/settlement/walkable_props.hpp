#pragma once
#include "walkable_plan.hpp"
#include <functional>
#include <optional>

namespace omg::settlement::walkable {
enum class PropMesh { Tree, Lamp, Bench, Bins, Bollard, Cabinet, Planter };
// Only the standing hardware occupies the walking and driving envelopes.
// The grate is walkable. The crown and outreach are overhead reservations.
inline constexpr double sidewalkZ=-.011, pitHalfLength=.72, pitHalfWidth=.39;
inline constexpr double lampHeight=6.88, armReach=1.48, pedestrianLane=1.5;
struct TreeForm { double height, radiusX, radiusY, yaw; };
TreeForm treeForm(std::uint64_t variation);
inline constexpr double planetWalkLane=1.8, pocketHalfWidth=.30;
struct StreetSeat {
    Point normal{0,0,1};
    double height{}, embed{};
};
struct StreetProp {
    Point center,half;
    PropMesh mesh;
    std::uint64_t variation{};
    StreetSeat seat{};
    double pitWidth=pitHalfWidth;
};
Rect streetFootprint(const StreetProp&);
using Footing=std::function<std::optional<StreetSeat>(Rect ground,Rect overhead)>;
std::vector<StreetProp> furnishFrontage(const Plan &,std::uint64_t seed,const Footing &);
// The survey supplies the flat, unobstructed pavement constraint at placement time.
using StreetSupport=std::function<bool(Rect ground,Rect overhead)>;
std::vector<StreetProp> streetProps(const Plan&,std::uint64_t seed,const StreetSupport &support={});
bool streetPropValid(const Plan&,const std::vector<StreetProp>&);
}
