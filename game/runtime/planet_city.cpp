#include "game/runtime/planet_city.hpp"
#include "engine/logging/log.hpp"
#include "engine/settlement/approach.hpp"
#include <format>

namespace omg::settlement::walkable {
namespace {
using D=glm::dvec3;
using V=glm::vec3;
D vector(Point p) { return {p.x,p.y,p.z}; }
Point point(D v) { return {v.x,v.y,v.z}; }

// Subtract the improved street reservation from the survey pavement. Preserve
// triangle winding and the interpolated edge at both ends of the road.
void cutStreet(Mesh& mesh,const PlanetRoam& roam,const XiangzhouSite& site) {
    Mesh result;
    const auto& roads=site.district.roads;
    const auto emit=[&](const std::vector<Vertex>& polygon) {
        if(polygon.size()<3) return;
        unsigned start=result.vertices.size();
        result.vertices.insert(result.vertices.end(),polygon.begin(),polygon.end());
        for(unsigned j=2;j<polygon.size();++j)
            result.indices.insert(result.indices.end(),{start,start+j-1,start+j});
    };
    const auto distance=[&](const Vertex& v,int side) {
        auto p=roam.local(city::Point(v.position),v.position.z);
        if(side==0) return p.x-roads.front().a.x;
        if(side==1) return roads.back().b.x-p.x;
        const auto& road=p.x<roads.front().b.x?roads.front():roads.back();
        return road.halfWidth+road.sidewalkWidth+(side==2?p.y:-p.y);
    };
    std::vector<Vertex> polygon,within,beyond;
    for(size_t i=0;i<mesh.indices.size();i+=3) {
        polygon.clear();
        for(size_t j=i;j<i+3;++j) polygon.push_back(mesh.vertices[mesh.indices[j]]);
        for(int side=0;side<4 && !polygon.empty();++side) {
            within.clear(); beyond.clear();
            auto a=polygon.back();
            double da=distance(a,side);
            for(const auto& b:polygon) {
                double db=distance(b,side);
                if((da<0.)!=(db<0.)) {
                    auto v=a;
                    v.position=glm::mix(a.position,b.position,float(da/(da-db)));
                    within.push_back(v); beyond.push_back(v);
                }
                (db<0.?beyond:within).push_back(b);
                a=b;da=db;
            }
            emit(beyond);
            polygon.swap(within);
        }
    }
    for(auto& v:result.vertices) {
        auto p=roam.local(city::Point(v.position),v.position.z);
        v.position.z=float(site.surveyOrigin.z+roam.paving(p.x,p.y,p.z));
    }
    if(!result.indices.empty()) result.finalize();
    mesh=std::move(result);
}
}

PlanetCity::PlanetCity(const XiangzhouSite& site,city::Lease source,city::Id placeId,
                       std::function<bool(Point)> streetClear)
    :site_(site),source_(std::move(source)),graded_(std::make_shared<city::Snapshot>(*source_)),
     axes_{{site.surveyEast.x,site.surveyEast.y,0},{-site.surveyEast.y,site.surveyEast.x,0},{0,0,1}},
     local_(glm::transpose(axes_)),roam(site,*source_),place(placeId) {
    local_[3]=glm::vec4(-glm::transpose(axes_)*vector(site.surveyOrigin),1.);
    auto& s=*graded_;
    std::erase_if(s.buildings,[&](const auto& b){return roam.replaced(b.id);});
    auto& grid=s.grid.value();
    s.pavement=city::pave(s.graph,std::cref(grid));
    for(auto m:{&s.pavement.streets,&s.pavement.sidewalks,&s.pavement.junctions})
        cutStreet(*m,roam,site);
    grid.grade([&](city::Point q,double z){
        auto p=roam.local(q,z);
        return site.surveyOrigin.z+roam.terrain(p.x,p.y,p.z);
    });
    paths_=std::make_shared<Mesh>();
    for(auto& b:s.buildings) {
        b.base+=grid(b.entrance).height-source_->grid.value()(b.entrance).height;
        const auto lot=std::ranges::find(s.parcels,b.parcel,&city::Parcel::id);
        if(lot==s.parcels.end()) throw std::logic_error("missing survey parcel");
        city::home::appendApproach(*paths_,grid,*lot,b);
        buildings_[b.id].mesh=std::make_shared<Mesh>(city::buildingMesh(b,true));
    }
    if(!paths_->indices.empty()) paths_->finalize();
    homes_.emplace(s,*paths_,[this,clear=std::move(streetClear)](D target){
        return clear(roam.local(city::Point(target),target.z));
    });
    ground_=city::surveySurface(s);
    for(auto& v:ground_->vertices) {
        auto p=roam.local(city::Point(v.position),v.position.z);
        // The finished grade and ramps own the top surface within the cut.
        const double inset=std::min({p.x+66.,85.-p.x,47.-std::abs(p.y)});
        v.position.z-=float(.065+.12*glm::smoothstep(0.,3.,inset));
    }
    ground_->finalize();
    plants_=city::plantStreets(s);
    std::erase_if(plants_.trees,[&](const auto& tree){
        auto p=roam.local(city::Point(tree.transform[3]),tree.transform[3].z);
        return std::ranges::any_of(site.district.parcels,[&](const auto& lot){
            auto b=lot.footprint;
            return p.x>b.x0-1 && p.x<b.x1+1 && p.y>b.y0-1 && p.y<b.y1+1;
        }) || (p.x>-43 && p.x<74 && std::abs(p.y)<8.);
    });
    farms_=city::farmMesh(s);
    log(LogLevel::info,std::format("[SurveyCity] layout={} buildings={} replaced={} roads={} trees={} fields={}",
        site.surveyLayout,s.buildings.size(),source_->buildings.size()-s.buildings.size(),
        s.graph.edges.size(),plants_.trees.size(),s.fields.size()));
}

glm::vec4 PlanetCity::coverage() const {
    return {V(local_*glm::vec4(0,0,site_.surveyOrigin.z,1)),float(graded_->grid->extent())};
}
void PlanetCity::draw(Frame& f,double seconds) {
    const auto vp=f.viewProjection,light=f.light.shadowViewProjection;
    const auto eye=f.eyeWorld;
    f.viewProjection=vp*local_;
    f.light.shadowViewProjection=light*local_;
    f.eyeWorld=V(vector(site_.surveyOrigin)+axes_*D(eye));
    const auto first=f.draws.size();
    std::array<Material,8> materials{};
    submitInstance(f,{ground_,{}},glm::mat4(1),materials,false);
    for(auto i=first;i<f.draws.size();++i) f.draws[i].coverage.region=Coverage::Region::Interior;
    auto& pavement=graded_->pavement;
    for(auto mesh:{&pavement.streets,&pavement.junctions,&pavement.sidewalks})
        if(!mesh->indices.empty())
            submitInstance(f,{{graded_,mesh},{}},glm::mat4(1),materials,false);
    if(!paths_->indices.empty()) submitInstance(f,{paths_,{}},glm::mat4(1),materials,false);
    if(farms_) submitInstance(f,{farms_,{}},glm::mat4(1),materials);
    for(auto& t:plants_.trees)
        submitInstance(f,t.palm?plants_.palm:plants_.crown,t.transform,materials);
    constexpr double range=32.;
    for(const auto& [id,lot]:homes_->lots())
        if(lot.distance(city::Point(f.eyeWorld))>range)
            submitInstance(f,buildings_.at(id),glm::mat4(1),materials);
    scene_.draw(f,*homes_,seconds,0,0,range);
    for(auto& l:f.lights) {
        l.positionRange={V(local_*glm::vec4(V(l.positionRange),1)),l.positionRange.w};
        l.directionOuter={glm::mat3(local_)*V(l.directionOuter),l.directionOuter.w};
        l.params.z-=float(site_.surveyOrigin.z);
        l.params.w-=float(site_.surveyOrigin.z);
    }
    for(auto i=first;i<f.draws.size();++i) f.draws[i].model=local_*f.draws[i].model;
    f.eyeWorld=eye;
    f.viewProjection=vp;
    f.light.shadowViewProjection=light;
}
Point PlanetCity::feet() const {
    auto p=homes_->session().feet;
    return roam.local(city::Point(p),p.z);
}
Point PlanetCity::eye() const {
    auto p=homes_->eye();
    return roam.local(city::Point(p),p.z);
}
Point PlanetCity::facing() const { return point(glm::transpose(axes_)*homes_->facing()); }
bool PlanetCity::approach(Point feet,Point facing,env::Outdoor outside) {
    visiting_=homes_->approach(vector(site_.surveyPoint(feet)),axes_*vector(facing),outside);
    return visiting_;
}
void PlanetCity::step(city::home::Intent in,double dt,env::Outdoor outside,double seconds) {
    homes_->stepPlanet(in,dt,outside,seconds);
}
bool PlanetCity::leaving() const {
    return !homes_->nearby() || homes_->activePlan().levels.empty();
}
const env::Room* PlanetCity::room() {
    if(!visiting_ || !homes_->room()) return nullptr;
    auto id=homes_->nearby();
    const auto& rooms=homes_->residence(id).plan.rooms;
    const auto it=std::ranges::find(rooms,homes_->room(),&city::home::Room::id);
    return &homes_->session().homes.at(id).air.at(it-rooms.begin());
}
unsigned PlanetCity::floor() const {
    auto& plan=homes_->activePlan();
    const auto z=plan.local(homes_->session().feet).z;
    unsigned result=0;
    for(unsigned i=1;i<plan.levels.size();++i)
        if(z>=plan.levels[i].inside.lo.z) result=i;
    return result;
}
void PlanetCity::capture(planet::DistrictState& d) const {
    d.feet=vector(feet());
    d.facing=vector(facing());
    d.building=homes_->nearby();
    d.floor=floor();
    const auto& s=homes_->session().homes.at(*d.building);
    d.rooms=s.air;
    d.deadbolt=s.deadbolt;
    for(size_t i=0;i<s.doors.size();++i)
        d.doors.push_back({s.doors[i],s.targetDegrees[i]/90.,!i && s.boltTarget});
    for(bool w:s.windows) d.windows.push_back(double(w));
}
void PlanetCity::restore(const planet::DistrictState& d,env::Outdoor outside) {
    auto id=d.building.value();
    if(!homes_->lots().contains(id) || d.air) throw std::invalid_argument("unknown home in slot");
    const auto& plan=homes_->residence(id).plan;
    city::home::State state;
    state.lights.assign(plan.rooms.size(),plan.powered);
    state.air=d.rooms;
    state.deadbolt=d.deadbolt;
    state.boltTarget=d.doors.at(0).locked;
    for(const auto& door:d.doors) {
        auto degrees=unsigned(std::round(door.target*90));
        if(degrees/90.!=door.target || (!state.doors.empty() && door.locked))
            throw std::invalid_argument("invalid saved home opening");
        state.doors.push_back(door.progress);
        state.targetDegrees.push_back(degrees);
    }
    for(double w:d.windows) state.windows.push_back(w!=0.);
    homes_->resume(id,vector(site_.surveyPoint(point(d.feet))),axes_*d.facing,std::move(state),outside);
    visiting_=true;
    if(floor()!=d.floor) throw std::invalid_argument("saved home floor mismatch");
}
}

namespace omg::settlement::walkable {
void PlanetCity::visitHome(env::Outdoor outside) {
    // Spawn on a real frontage, then exercise the same door, stair collision
    // and indoor air network as interactive play.
    for(const auto& [id,lot]:homes_->lots()) {
        if(lot.building->use!=city::Use::Apartment && lot.building->use!=city::Use::House) continue;
        const auto& plan=homes_->residence(id).plan;
        if(plan.levels.empty()) continue;
        const auto x=plan.doors.front().closed.center().x;
        const auto start=plan.world({x,-2.75,0});
        auto p=roam.local(city::Point(start),start.z);
        if(std::hypot(p.x,p.y)<100.) continue;
        const auto direction=point(glm::transpose(axes_)*D(plan.y,0));
        if(!approach(p,direction,outside) || homes_->nearby()!=id)
            throw std::runtime_error("surveyed entry apron is obstructed");
        constexpr double dt=1./60.;
        const auto advance=[&](double target){
            for(int i=0;i<300;++i) {
                const double remaining=target-plan.local(homes_->session().feet).y;
                if(remaining<.001) return;
                city::home::Intent in;
                in.move.y=std::min(1.,remaining/(1.82*dt));
                step(in,dt,outside,dt);
            }
            throw std::runtime_error(std::format("blocked survey entry {} at y={}",id,plan.local(homes_->session().feet).y));
        };
        advance(-1.5);
        step({.tilt=-.21,.use=true},dt,outside,dt);
        for(int i=0;i<60;++i) step({},dt,outside,dt);
        if(homes_->session().homes.at(id).doors.front()!=1.)
            throw std::runtime_error("survey entrance did not open");
        advance(1.65);
        if(!homes_->room()) throw std::runtime_error("survey replay did not reach the hall");
        log(LogLevel::info,std::format("[SurveyHome] entered={} rooms={} levels={}",id,plan.rooms.size(),plan.levels.size()));
        return;
    }
    throw std::runtime_error("no surveyed house for replay");
}
}
