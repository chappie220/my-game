#include "game/settlement/planet_roam.hpp"
#include "game/settlement/street_crossing.hpp"
#include "game/settlement/walkable_props.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <array>

namespace omg::settlement::walkable {
namespace {
using V=city::Point;
using vehicles::Obb;

int slabCell(double x) { return int(std::floor(x/6.)); }

Obb footprint(Rect r) {
    return {float((r.x0+r.x1)/2),float((r.y0+r.y1)/2),0,0,
            float((r.x1-r.x0)/2),float((r.y1-r.y0)/2),0};
}
}

PlanetRoam::PlanetRoam(const XiangzhouSite& site,const city::Snapshot& survey)
    :site_(site),survey_(survey) {
    if(site.surveyLayout!=survey.site.layout.id) throw std::logic_error("road index belongs to a different survey");
    const auto xy=[this](V p) {
        const auto q=local(p,site_.surveyOrigin.z);
        return V{q.x,q.y};
    };
    const auto street=std::ranges::find(survey.graph.edges,site.surveyRoad,&city::Edge::id);
    if(street==survey.graph.edges.end()) throw std::logic_error("playable frontage missing from survey");
    const auto segment=site.surveySegment;
    const auto halfWidth=street->width*.5;
    if(street->width!=city::frontageWidth) throw std::logic_error("incompatible frontage reservation");
    auto lo=xy(street->line[segment-1]).x,hi=xy(street->line[segment]).x;
    junctionX_=std::max(lo,hi);
    const double sign=hi>lo?1.:-1.;
    if(segment==1) lo+=sign*city::approachCut(survey.graph,street->a,halfWidth);
    if(segment+1==street->line.size()) hi-=sign*city::approachCut(survey.graph,street->b,halfWidth);
    approachStart_=std::min(lo,hi);
    approachEnd_=std::max(lo,hi);
    for(const auto& edge:survey.graph.edges) {
        const double half=edge.width*.5;
        // Same station profile as city::pave, excluding the sidewalk.
        const auto a=city::approachCut(survey.graph,edge.a,half);
        const auto b=city::approachCut(survey.graph,edge.b,half);
        double span=0.;
        for(size_t i=1;i<edge.line.size();++i)
            span+=glm::distance(edge.line[i-1],edge.line[i]);
        const city::Crossings crossings(edge.road,span-a-b,a,b);
        double station=-a;
        for(std::size_t i=1;i<edge.line.size();++i) {
            auto p=xy(edge.line[i-1]),d=xy(edge.line[i])-p;
            auto length=glm::length(d);
            const bool frontage=edge.id==site.surveyRoad && i==segment;
            roads_.push_back({p,d/length,length,half,edge.road!=city::Road::Path,
                              frontage,station,crossings});
            station+=length;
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
city::RoadSection PlanetRoam::section(double x) const {
    const auto &road=site_.district.roads.front();
    auto section=frontageSection(x,road.halfWidth,road.sidewalkWidth);
    // Meet the surveyed crown at the chord without moving either kerb.
    const auto survey=city::RoadSection::surveyed(.5*city::frontageWidth);
    const auto distance=std::min(x-approachStart_,approachEnd_-x);
    const auto weight=glm::smoothstep(0.,city::Crossings::stopEnd,distance);
    section.gutter=std::lerp(survey.gutter,section.gutter,weight);
    section.crown=survey.crown*(1.-weight);
    section.rise=std::lerp(survey.rise,section.rise,weight);
    return section;
}
city::Pavement PlanetRoam::pavement(city::Graph &graph,const city::Survey &grid,WalkGrade grade) {
    std::array<V,crossingCuts.size()> cuts;
    std::ranges::transform(crossingCuts,cuts.begin(),[this](double x) {
        const auto p=site_.surveyPoint({x,0});
        return V{p.x,p.y};
    });
    std::vector<Rect> courts;
    for(const auto &lot:site_.district.parcels) courts.push_back(forecourt(site_.district,lot));
    const V east{site_.surveyEast.x,site_.surveyEast.y};
    const auto extend=[&](V edge,V direction)->std::optional<city::ForecourtPoint> {
        const auto p=local(edge,site_.surveyOrigin.z);
        const double along=glm::dot(direction,east);
        // Only the outward-facing boundary of this side of the street can
        // reach its shops. Cross streets have their own outside boundaries.
        if(along*p.y>=0. || std::abs(along)<1.e-4) return std::nullopt;
        for(const auto &court:courts) {
            if(p.x<court.x0 || p.x>court.x1 || p.y*court.y0<=0.) continue;
            const double front=p.y<0 ? court.y0 : court.y1;
            if(std::abs(p.y)>=std::abs(front)) continue;
            const auto q=site_.surveyPoint({p.x,front});
            return city::ForecourtPoint{{q.x,q.y},sidewalkZ-XiangzhouSite::grade(p.x,front,0.)};
        }
        return std::nullopt;
    };
    auto pavement=city::paveWithProfile(graph,grid,{},[this](const city::Edge &edge,size_t j,V p){
        if(edge.id==site_.surveyRoad && j==site_.surveySegment)
            return section(local(p,site_.surveyOrigin.z).x);
        return city::RoadSection::surveyed(edge.width*.5);
    },city::ProfileCuts{site_.surveyRoad,site_.surveySegment,cuts},extend);
    if(grade==WalkGrade::drained) {
        // Lower the kerb rim by 1.25% of the clear slab width. The road toe
        // and the porch boundary are invariant, including on the house ramp.
        auto &mesh=pavement.sidewalks;
        const auto &road=site_.district.roads.front();
        const double kerb=section(0).kerb, rim=road.halfWidth+kerb;
        for(auto &v:mesh.vertices) {
            const auto p=local(V(v.position),v.position.z);
            if(std::abs(p.y)>rim+.0005) continue;
            const auto taper=glm::smoothstep(0.,3.,std::min({p.x-road.a.x,
                site_.district.roads.back().b.x-p.x,std::max(stopWest-p.x,p.x-stopEast),
                p.x-approachStart_-city::Crossings::stopEnd,approachEnd_-p.x-city::Crossings::stopEnd}));
            const double rise=v.metalRough.y==float(city::Paving::kerb) ? v.metalRough.x : 1.;
            v.position.z-=float(.0125*(road.sidewalkWidth-kerb)*taper*rise);
        }
        for(std::size_t i=0;i<mesh.indices.size();i+=3) {
            auto &a=mesh.vertices[mesh.indices[i]],&b=mesh.vertices[mesh.indices[i+1]],
                 &c=mesh.vertices[mesh.indices[i+2]];
            a.normal=b.normal=c.normal=glm::normalize(glm::cross(b.position-a.position,c.position-a.position));
        }
        mesh.finalize();
    }
    chart(pavement.streets);
    chart(pavement.junctions);
    chart(pavement.sidewalks);
    slabs_.clear();
    indexSlabs(pavement.sidewalks);
    return pavement;
}

void PlanetRoam::chart(Mesh &mesh) const {
    // One metric chart keeps tile seams and normal maps continuous across
    // changes of width, direction and mesh ownership.
    const glm::vec3 east(site_.surveyEast.x,site_.surveyEast.y,0);
    for(auto &v:mesh.vertices) {
        if(v.metalRough.y==float(city::Paving::kerb)) continue;
        const auto p=local(V(v.position),v.position.z);
        v.uv={p.x,p.y};
        const auto tangent=east-v.normal*glm::dot(east,v.normal);
        v.tangent={glm::normalize(tangent),1};
    }
}

void PlanetRoam::finishApproaches(Mesh &mesh) {
    for(auto &v:mesh.vertices) {
        v.normal={0,0,0};
        v.metalRough={0,float(city::Paving::slab)};
        v.albedo=city::slabTint;
    }
    for(size_t i=0;i<mesh.indices.size();i+=3) {
        auto &a=mesh.vertices[mesh.indices[i]],&b=mesh.vertices[mesh.indices[i+1]],
             &c=mesh.vertices[mesh.indices[i+2]];
        const auto n=glm::cross(b.position-a.position,c.position-a.position);
        a.normal+=n;
        b.normal+=n;
        c.normal+=n;
    }
    for(auto &v:mesh.vertices) v.normal=glm::normalize(v.normal);
    chart(mesh);
    indexSlabs(mesh);
    mesh.finalize();
}

void PlanetRoam::indexSlabs(const Mesh &mesh) {
    // The outside of a junction is curved and can cross several road
    // segments. Walk the actual slab triangles, including their ramp grades.
    for(size_t i=0;i<mesh.indices.size();i+=3) {
        if(mesh.vertices[mesh.indices[i]].metalRough.y!=float(city::Paving::slab)) continue;
        const auto corner=[&](size_t j) {
            const auto v=mesh.vertices[mesh.indices[i+j]].position;
            const auto p=local(V(v),v.z);
            return glm::dvec3{p.x,p.y,p.z};
        };
        const auto a=corner(0),b=corner(1),c=corner(2);
        const auto u=b-a,v=c-a;
        const Slab face{a,u,v,glm::inverse(glm::dmat2(V(u),V(v)))};
        const auto lo=glm::min(a,glm::min(b,c)),hi=glm::max(a,glm::max(b,c));
        for(int x=slabCell(lo.x);x<=slabCell(hi.x);++x)
            for(int y=slabCell(lo.y);y<=slabCell(hi.y);++y)
                slabs_[{x,y}].push_back(face);
    }
}

bool PlanetRoam::blocked(Point p) const {
    const Obb body{float(p.x),float(p.y),0,0,.26f,.26f,0};
    return std::ranges::any_of(buildings_,[&](const Obb& b){return vehicles::footprintOverlap(body,b);});
}

bool PlanetRoam::clearSidewalk(Rect strip,Rect canopy) const {
    if(strip.x0<approachStart_+city::Crossings::stopEnd ||
       strip.x1>approachEnd_-city::Crossings::stopEnd) return false;
    const auto profile=section((strip.x0+strip.x1)*.5);
    const auto inner=std::min(std::abs(strip.y0),std::abs(strip.y1));
    const auto outer=std::max(std::abs(strip.y0),std::abs(strip.y1));
    if(inner<profile.lane+profile.kerb || outer>profile.half) return false;

    // Reject crossing rights of way over the whole rectangle, including
    // diagonal roads that enter and leave between two corner samples.
    for(const auto &road:roads_) {
        if(road.frontage) continue;
        const auto end=road.start+road.direction*road.length;
        if(std::max(road.start.x,end.x)+road.half<strip.x0 ||
           std::min(road.start.x,end.x)-road.half>strip.x1 ||
           std::max(road.start.y,end.y)+road.half<strip.y0 ||
           std::min(road.start.y,end.y)-road.half>strip.y1) continue;
        const V normal{-road.direction.y,road.direction.x};
        const V center{(strip.x0+strip.x1)*.5,(strip.y0+strip.y1)*.5};
        const V half{(strip.x1-strip.x0)*.5,(strip.y1-strip.y0)*.5};
        if(std::abs(glm::dot(center-road.start,normal))<=road.half+glm::dot(half,glm::abs(normal)))
            return false;
    }
    const auto occupiedByBuilding=[&](Rect r,double margin) {
        auto body=footprint(r);
        body.hx+=float(margin);
        body.hy+=float(margin);
        return std::ranges::any_of(buildings_,[&](const Obb &b){return vehicles::footprintOverlap(body,b);});
    };
    if(occupiedByBuilding(strip,0.) || occupiedByBuilding(canopy,1.3)) return false;
    for(const auto &lot:survey_.buildings) {
        if(replaced(lot.id)) continue;
        const auto entry=local(lot.entrance,lot.base);
        if(entry.y*strip.y0>0. && std::abs(entry.y)<profile.half+lot.apron+2. &&
           entry.x+1.8>strip.x0 && entry.x-1.8<strip.x1) return false;
    }
    return true;
}

std::optional<double> PlanetRoam::support(double x,double y,bool driving) const {
    const auto q=site_.surveyPoint({x,y});
    const auto& grid=*survey_.grid;
    if(std::max(std::abs(q.x),std::abs(q.y))>grid.extent()) return {};
    const auto g=grid({q.x,q.y});
    if(g.water>=.5 || g.river>=.5 || g.slope>(driving?.22:.55)) return {};
    const double z=terrain(x,y,g.height-site_.surveyOrigin.z);
    const V p{x,y};
    if(!driving) {
        const auto cell=slabs_.find({slabCell(x),slabCell(y)});
        std::optional<double> top;
        if(cell!=slabs_.end()) for(const auto &face:cell->second) {
            const auto uv=face.inverse*(p-V(face.origin));
            if(uv.x<0 || uv.y<0 || uv.x+uv.y>1.) continue;
            const double h=face.origin.z+uv.x*face.u.z+uv.y*face.v.z;
            if(!top || h>*top) top=h;
        }
        if(top) return top;
    }
    if(driving && std::ranges::any_of(islands_,[&](V center){return glm::distance(center,p)<2.8;}))
        return {};
    // Intersections are the union of the incident swept lane strips.
    // The published pavement stores float positions in survey space.
    // Include that rounding interval on the outside edge of the footway.
    const double edgeTolerance=grid.extent()*std::numeric_limits<float>::epsilon();
    double lift=0.;
    for(const auto& road:roads_) {
        if(driving&&!road.motor) continue;
        const auto d=p-road.start;
        const auto t=std::clamp(glm::dot(d,road.direction),0.,road.length);
        const auto r=d-road.direction*t;
        auto shape=road.frontage ? section(x) : city::RoadSection::surveyed(road.half);
        const auto outer=shape.half+edgeTolerance;
        if(glm::dot(r,r)>outer*outer) continue;
        const auto distance=glm::length(r);
        if(distance<=shape.lane)
            lift=std::max(lift,shape.roadHeight(distance));
        else if(!driving) {
            shape.rise*=road.crossings.ramp(road.station+t);
            lift=std::max(lift,shape.footwayHeight(distance));
        }
    }
    if(lift>0.) return z+lift;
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
    constexpr double ahead=cruiseAhead;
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
