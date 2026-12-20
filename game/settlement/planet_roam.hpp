#pragma once

#include "engine/settlement/paving_surface.hpp"
#include "game/settlement/xiangzhou_site.hpp"
#include "game/vehicles/vehicles.hpp"
#include <map>
#include <unordered_set>

namespace omg::settlement::walkable {
// Keeps survey geometry and controls in the same street coordinates. The
// immutable site and its full-resolution survey outlive this index.
class PlanetRoam {
public:
    PlanetRoam(const XiangzhouSite&,const city::Snapshot&);
    double forwardJunction() const { return junctionX_; }
    Point local(city::Point surveyXY,double elevation) const;
    double terrain(double x,double y) const;
    double terrain(double x,double y,double localZ) const;
    enum class WalkGrade { level, drained };
    city::Pavement pavement(city::Graph &,const city::Survey &,WalkGrade = WalkGrade::level);
    void finishApproaches(Mesh &);
    bool clearSidewalk(Rect strip,Rect canopy) const;
    bool replaced(city::Id id) const { return replaced_.contains(id); }
    bool blocked(Point feet) const;
    std::optional<double> walk(double x,double y) const;
    std::optional<float> drive(float x,float y) const;
    bool occupied(const vehicles::Obb&) const;
    vehicles::Input cruise(const vehicles::Vehicle&) const;
private:
    struct Segment {
        city::Point start, direction;
        double length, half;
        bool motor, frontage;
        double station;
        city::Crossings crossings;
    };
    const XiangzhouSite& site_;
    const city::Snapshot& survey_;
    double approachStart_, approachEnd_, junctionX_;
    city::RoadSection section(double x) const;
    std::vector<Segment> roads_;
    std::vector<city::Point> islands_;
    std::unordered_set<city::Id> replaced_;
    std::vector<vehicles::Obb> buildings_;
    struct Slab {
        glm::dvec3 origin,u,v;
        glm::dmat2 inverse;
    };
    std::map<std::pair<int,int>,std::vector<Slab>> slabs_;
    void chart(Mesh &) const;
    void indexSlabs(const Mesh &);
    std::optional<double> support(double x,double y,bool driving) const;
};
}
