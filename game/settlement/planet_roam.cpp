#include "game/settlement/planet_roam.hpp"
#include "engine/settlement/stream.hpp"

namespace omg::settlement::walkable {
namespace {
using V=city::Point;
using vehicles::Obb;

Obb footprint(Rect r) {
    return {float((r.x0+r.x1)/2),float((r.y0+r.y1)/2),0,0,
            float((r.x1-r.x0)/2),float((r.y1-r.y0)/2),0};
}
// Match the finished asphalt height at the two cut lines and recover the
// crown and curb heights of the unmodified survey over the next four metres.
double shoulder(const Plan& district,double x,double y,double height) {
    const auto& front=district.roads.front();
    const auto& back=district.roads.back();
    const auto& side=x<=front.b.x?front:back;
    const double lateral=std::abs(y)-side.halfWidth;
    const auto distance=std::max({front.a.x-x,x-back.b.x,lateral-side.sidewalkWidth});
    return std::lerp(lateral>0.?-.011:-.057,height,glm::smoothstep(0.,4.,distance));
}
}

PlanetRoam::PlanetRoam(const XiangzhouSite& site,const city::Snapshot& survey)
    :site_(site),survey_(survey) {
    if(site.surveyLayout!=survey.site.layout.id) throw std::logic_error("road index belongs to a different survey");
    const auto xy=[this](V p) {
        const auto q=local(p,site_.surveyOrigin.z);
        return V{q.x,q.y};
    };
    for(const auto& edge:survey.graph.edges) {
        const double half=edge.width*.5;
        // Same station profile as city::pave, excluding the sidewalk.
        const auto lane=half-std::min(.29*half,1.52);
        for(std::size_t i=1;i<edge.line.size();++i) {
            auto p=xy(edge.line[i-1]),d=xy(edge.line[i])-p;
            auto length=glm::length(d);
            roads_.push_back({p,d/length,length,lane,half,edge.road!=city::Road::Path});
        }
    }
    for(const auto& j:survey.graph.intersections)
        if(j.kind==city::Junction::Roundabout)
            islands_.push_back(xy(survey.graph.nodes.at(j.node).p));
    for(const auto& b:survey.buildings) {
        // Generated footprints are rectangles, potentially rotated relative
        // to the street. Never delete whole blocks or use their bounding box.
        const auto& f=b.footprint;
        const auto center=xy((f[0]+f[2])*.5),axis=xy(f[1])-xy(f[0]);
        const Obb body{float(center.x),float(center.y),0,float(std::atan2(axis.y,axis.x)),
                       float(.5*glm::length(axis)),float(.5*glm::distance(f[0],f[3])),0};
        if(std::ranges::any_of(site.district.parcels,[&](const Parcel& lot) {
            return vehicles::footprintOverlap(body,footprint(lot.footprint));
        })) replaced_.insert(b.id);
        else buildings_.push_back(body);
    }
}

Point PlanetRoam::local(V q,double elevation) const {
    const auto& u=site_.surveyEast;
    const auto& o=site_.surveyOrigin;
    const double x=q.x-o.x,y=q.y-o.y;
    return {x*u.x+y*u.y,y*u.x-x*u.y,elevation-o.z};
}
double PlanetRoam::terrain(double x,double y,double localZ) const {
    return XiangzhouSite::grade(x,y,localZ);
}
double PlanetRoam::terrain(double x,double y) const {
    const auto p=site_.surveyPoint({x,y});
    return terrain(x,y,(*survey_.grid)({p.x,p.y}).height-site_.surveyOrigin.z);
}
double PlanetRoam::paving(double x,double y,double localZ) const {
    const auto q=site_.surveyPoint({x,y});
    const double raw=(*survey_.grid)({q.x,q.y}).height-site_.surveyOrigin.z;
    return shoulder(site_.district,x,y,terrain(x,y,raw)+(localZ-raw));
}
bool PlanetRoam::blocked(Point p) const {
    const Obb body{float(p.x),float(p.y),0,0,.26f,.26f,0};
    return std::ranges::any_of(buildings_,[&](const Obb& b){return vehicles::footprintOverlap(body,b);});
}

std::optional<double> PlanetRoam::support(double x,double y,bool driving) const {
    const auto q=site_.surveyPoint({x,y});
    const auto& grid=*survey_.grid;
    if(std::max(std::abs(q.x),std::abs(q.y))>grid.extent()) return {};
    const auto g=grid({q.x,q.y});
    if(g.water>=.5 || g.river>=.5 || g.slope>(driving?.22:.55)) return {};
    for(const auto& r:site_.district.roads) {
        if(x<r.a.x||x>r.b.x) continue;
        const auto d=std::abs(y-r.a.y);
        if(d<r.halfWidth) return -.057;
        if(d<r.halfWidth+r.sidewalkWidth)
            return driving?std::nullopt:std::optional{-.011};
    }
    const V p{x,y};
    if(driving && std::ranges::any_of(islands_,[&](V center){return glm::distance(center,p)<2.8;}))
        return {};
    const double z=terrain(x,y,g.height-site_.surveyOrigin.z);
    // Intersections are the union of the incident swept lane strips.
    double lift=0.;
    for(const auto& road:roads_) {
        if(driving&&!road.motor) continue;
        const auto d=p-road.start;
        const auto t=std::clamp(glm::dot(d,road.direction),0.,road.length);
        const auto r=d-road.direction*t;
        if(std::abs(r.x)>road.half||std::abs(r.y)>road.half) continue;
        const auto distance=glm::length(r);
        if(distance<=road.lane)
            lift=std::max(lift,.14-.05*distance/road.lane);
        else if(!driving&&distance<=road.half) lift=.18;
    }
    if(lift>0.) return shoulder(site_.district,x,y,z+lift);
    if(driving) return {};
    return z;
}

std::optional<double> PlanetRoam::walk(double x,double y) const {
    return support(x,y,false);
}
std::optional<float> PlanetRoam::drive(float x,float y) const {
    return support(x,y,true);
}
bool PlanetRoam::occupied(const Obb& car) const {
    // Wheel contacts alone cannot constrain a bumper when turning at a curb.
    const auto c=std::cos(car.yaw),s=std::sin(car.yaw);
    for(auto u:{-car.hx,car.hx}) for(auto v:{-car.hy,car.hy})
        if(!drive(car.x+u*c-v*s,car.y+u*s+v*c)) return true;
    for(const auto& lot:site_.district.parcels)
        if(vehicles::footprintOverlap(car,footprint(lot.footprint))) return true;
    return std::ranges::any_of(buildings_,[&](const Obb& b){return vehicles::footprintOverlap(car,b);});
}

vehicles::Input PlanetRoam::cruise(const vehicles::Vehicle& car) const {
    // Pure pursuit along the core and the nearest onward street centerline.
    // The replay uses the same steering limits, contacts and fixed ticks as input.
    constexpr double ahead=8.;
    const auto x=car.x+ahead;
    double y=0.;
    if(x>site_.district.roads.back().b.x) {
        std::optional<double> target;
        for(const auto& r:roads_) {
            if(!r.motor||std::abs(r.direction.x)<.7) continue;
            const auto t=(x-r.start.x)/r.direction.x;
            if(t<0.||t>r.length) continue;
            const auto cross=r.start.y+t*r.direction.y;
            if(!target||std::abs(cross-car.y)<std::abs(*target-car.y)) target=cross;
        }
        if(!target) throw std::runtime_error("survey has no forward connection for driving replay");
        y=*target;
    }
    const auto dy=y-car.y;
    const auto curvature=2.*(dy*std::cos(car.yaw)-ahead*std::sin(car.yaw))/(ahead*ahead+dy*dy);
    const auto steer=std::atan(vehicles::spec(car.model).base*curvature);
    return {1.f,float(steer*(1.+.086*std::abs(car.speed))/.55),false};
}
}
