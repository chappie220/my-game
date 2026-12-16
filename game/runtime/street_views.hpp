#pragma once
#include "game/settlement/walkable_props.hpp"
#include <span>

namespace omg::settlement::walkable {
class PlanetRoam;
struct StreetShot {
    Point eye,aim;
    float fov;
};
StreetShot facadeShot(const Plan &,const PlanetRoam &);
StreetShot fixtureShot(std::span<const StreetProp>,const PlanetRoam &);
}
