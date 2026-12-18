#include "game/runtime/street_views.hpp"
#include "game/runtime/street_furniture.hpp"
#include "game/settlement/planet_roam.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>

namespace omg::settlement::walkable {
namespace {
// Inspection views use the district roadway, clear of the parked cars.
std::optional<Point> streetEye(const PlanetRoam &roam,double x,double y,double height) {
    const auto ground=roam.drive(float(x),float(y));
    if(!ground || roam.blocked({x,y,0.})) return std::nullopt;
    for(const auto &bay:parkingBays)
        if(std::abs(x-bay.x)<bayHalfLength+.3 && std::abs(y-bay.y)<1.4)
            return std::nullopt;
    return Point{x,y,*ground+height};
}
}

StreetShot skyShot(std::span<const StreetProp> props,const PlanetRoam &roam,double westYaw) {
    // Face the setting sun independently of the survey road's bearing.
    // Rank clear lanes by the projected position of a real lamp head.
    std::optional<StreetShot> best;
    double score=std::numeric_limits<double>::infinity();
    const double dx=std::cos(westYaw),dy=std::sin(westYaw);
    for(const auto &lamp:props) {
        if(lamp.mesh!=PropMesh::Lamp) continue;
        for(double y:{-.45,-2.2,2.2}) for(double x=-34.;x<=36.;x+=1.) {
            const double u=lamp.center.x-x;
            const double v=lamp.center.y-std::copysign(lensReach,lamp.center.y)-y;
            const double depth=u*dx+v*dy,offset=u*dy-v*dx;
            if(depth<4. || depth>15.) continue;
            const double rank=std::abs(depth-7.)+.65*std::abs(std::abs(offset)-4.)+.17*(x+34.)+.71*std::abs(y+.45);
            if(rank>=score) continue;
            const auto eye=streetEye(roam,x,y,1.75);
            if(!eye) continue;
            best=StreetShot{*eye,{eye->x+dx,eye->y+dy,eye->z+.47},1.255f};
            score=rank;
        }
    }
    if(!best) throw std::logic_error("sky inspection requires a lamp visible from a clear lane");
    return *best;
}

StreetShot facadeShot(const Plan &plan,const PlanetRoam &roam) {
    const auto lot=std::ranges::find_if(plan.parcels,[](const Parcel &p) {
        return p.kind==Kind::MixedUse && p.origin.y>0;
    });
    if(lot==plan.parcels.end()) throw std::logic_error("missing arterial apartment frontage");
    // Look through the protected crossing toward the inner balcony stack.
    // The five-storey frontage is on either side of the crossing by seed.
    const double toward=lot->origin.x<0 ? 1. : -1.;
    const double nearStop=toward>0 ? stopEast : stopWest;
    const auto eye=streetEye(roam,nearStop+14.*toward,-3.45,4.5);
    if(!eye) throw std::logic_error("apartment inspection requires a clear arterial lane");
    // Fit the near landing and the nearest parapet into the vertical field.
    const double x=lot->origin.x+10.*toward,y=lot->origin.y-10.9;
    const double run=std::hypot(x-eye->x,y-eye->y);
    const auto depth=[&](double px,double py) {
        return ((px-eye->x)*(x-eye->x)+(py-eye->y)*(y-eye->y))/run;
    };
    const double low=std::atan2(-.057-eye->z,depth(nearStop,-plan.roads.front().halfWidth-.6));
    const double roof=3.6+2.97*(lot->floors-1)+.68;
    const double high=std::atan2(roof-eye->z,depth(lot->origin.x+15.6*toward,y));
    return {*eye,{x,y,eye->z+run*std::tan((low+high)*.5)},float(high-low+.16)};
}

StreetShot fixtureShot(std::span<const StreetProp> props,const PlanetRoam &roam) {
    std::optional<StreetShot> best;
    double score=std::numeric_limits<double>::infinity();
    for(const auto &tree:props) {
        if(tree.mesh!=PropMesh::Tree) continue;
        const auto form=treeForm(tree.variation);
        const auto root=tree.center;
        const double side=std::copysign(1.,root.y);
        for(const auto &lamp:props) {
            if(lamp.mesh!=PropMesh::Lamp || lamp.center.y*side<=0.) continue;
            const double dx=lamp.center.x-root.x;
            if(std::abs(dx)>10.) continue;
            // The tree is nearer the viewer. The arm projects against the
            // sky at the far end of the shot rather than along the sight ray.
            const auto eye=streetEye(roam,root.x-std::copysign(2.,dx),root.y-6.65*side,1.65);
            if(!eye) continue;
            const double rank=std::abs(dx)+std::abs(lamp.center.y-root.y);
            if(rank>=score) continue;
            const double aimX=root.x+.4*dx;
            const double run=std::hypot(aimX-eye->x,root.y-eye->y);
            const double along=(aimX-eye->x)/run,across=(root.y-eye->y)/run;
            const auto depth=[&](Point p) {return (p.x-eye->x)*along+(p.y-eye->y)*across;};
            const double nearPit=depth(root)-pitHalfLength*std::abs(along)-pitHalfWidth*std::abs(across);
            const double nearCrown=depth(root)-std::max(form.radiusX,form.radiusY);
            const double nearLight=depth(lamp.center)-(armReach+.8)*std::abs(across);
            const double low=std::atan2(sidewalkZ-eye->z,nearPit);
            const double high=std::max(std::atan2(sidewalkZ+form.height-eye->z,nearCrown),
                                       std::atan2(sidewalkZ+lampHeight-eye->z,nearLight));
            const auto aimZ=eye->z+run*std::tan((high+low)*.5);
            best=StreetShot{*eye,{aimX,root.y,aimZ},float(high-low+.14)};
            score=rank;
        }
    }
    if(!best) throw std::runtime_error("no adjacent tree and lamp visible from a clear lane");
    return *best;
}
}
