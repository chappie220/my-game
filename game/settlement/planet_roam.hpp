#pragma once

#include "engine/settlement/model.hpp"
#include "game/settlement/xiangzhou_site.hpp"
#include "game/vehicles/vehicles.hpp"
#include <unordered_set>

namespace omg::settlement::walkable {
// Keeps survey geometry and controls in the same street coordinates. The
// immutable site and its full-resolution survey outlive this index.
class PlanetRoam {
public:
    PlanetRoam(const XiangzhouSite&,const city::Snapshot&);
    Point local(city::Point surveyXY,double elevation) const;
    double terrain(double x,double y) const;
    double terrain(double x,double y,double localZ) const;
    double paving(double x,double y,double localZ) const;
    bool replaced(city::Id id) const { return replaced_.contains(id); }
    bool blocked(Point feet) const;
    std::optional<double> walk(double x,double y) const;
    std::optional<float> drive(float x,float y) const;
    bool occupied(const vehicles::Obb&) const;
    vehicles::Input cruise(const vehicles::Vehicle&) const;
private:
    struct Segment {
        city::Point start, direction;
        double length, lane, half;
        bool motor;
    };
    const XiangzhouSite& site_;
    const city::Snapshot& survey_;
    std::vector<Segment> roads_;
    std::vector<city::Point> islands_;
    std::unordered_set<city::Id> replaced_;
    std::vector<vehicles::Obb> buildings_;
    std::optional<double> support(double x,double y,bool driving) const;
};
}
