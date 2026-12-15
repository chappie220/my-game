#pragma once
#include "game/settlement/walkable_plan.hpp"
#include <functional>
#include <memory>
namespace omg {struct Mesh;}
namespace omg::settlement::walkable {
Rect districtTerrainBounds(const Plan&);
double districtTerrainHeight(const Plan&,double x,double y);
std::shared_ptr<const Mesh> districtTerrain(const Plan&);
std::function<double(double,double)> makeDistrictSupport(const Plan&);
}
