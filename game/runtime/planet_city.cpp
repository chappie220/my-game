#include "game/runtime/planet_city.hpp"
#include "game/runtime/highway_preview.hpp"
#include "game/runtime/street_furniture.hpp"
#include "engine/logging/log.hpp"
#include "game/runtime/surface_maps.hpp"
#include "game/runtime/city_maps.hpp"
#include "engine/settlement/approach.hpp"
#include <algorithm>
#include <cassert>
#include <format>

namespace omg::settlement::walkable {
namespace {
using D=glm::dvec3;
using V=glm::vec3;
D vector(Point p) { return {p.x,p.y,p.z}; }
Point point(D v) { return {v.x,v.y,v.z}; }

void bindScans(Material& mat) {
    const auto& scan=env::interiorAtlas();
    mat.albedoMap=scan.albedoMap;
    mat.normalMap=scan.normalMap;
    mat.ormMap=scan.ormMap;
    mat.normalScale=scan.normalScale;
}
}

void bindPlanetFurniture(std::span<Draw> batches) {
    // Parcel instances are either metric prop meshes or scaled shell boxes.
    // The latter mark every vertex for world projection in mesh.vert.
    constexpr float projectedUV=10000.f;
    for(auto& batch:batches)
        if(batch.instances && batch.material.model==Material::Model::Interior &&
           batch.mesh->vertices.front().uv.x<projectedUV)
            bindScans(batch.material);
}

PlanetCity::PlanetCity(const XiangzhouSite& site,city::Lease source,city::Id placeId,
                       std::uint64_t seed,std::vector<StreetProp> &props,
                       std::function<bool(Point)> streetClear)
    :site_(site),source_(std::move(source)),graded_(std::make_shared<city::Snapshot>(*source_)),
     axes_{{site.surveyEast.x,site.surveyEast.y,0},{-site.surveyEast.y,site.surveyEast.x,0},{0,0,1}},
     local_(glm::transpose(axes_)),roam(site,*source_),place(placeId) {
    local_[3]=glm::vec4(-glm::transpose(axes_)*vector(site.surveyOrigin),1.);
    auto& s=*graded_;
    std::erase_if(s.buildings,[&](const auto& b){return roam.replaced(b.id);});
    auto& grid=s.grid.value();
    grid.grade([&](city::Point q,double z){
        auto p=roam.local(q,z);
        return site.surveyOrigin.z+roam.terrain(p.x,p.y,p.z);
    });
    // Generate once on the graded survey. The core is a section of its
    // chosen edge, including both junctions, not a second road on top.
    s.pavement=roam.pavement(s.graph,std::cref(grid),PlanetRoam::WalkGrade::drained);
    props=planetStreetProps(site.district,seed,roam,s.graph,s.pavement);
    cutTreePits(s.pavement.sidewalks,props,local_);
    s.pavement.sidewalks.finalize();
    paths_=std::make_shared<Mesh>();
    for(auto& b:s.buildings) {
        b.base+=grid(b.entrance).height-source_->grid.value()(b.entrance).height;
        const auto lot=std::ranges::find(s.parcels,b.parcel,&city::Parcel::id);
        if(lot==s.parcels.end()) throw std::logic_error("missing survey parcel");
        city::home::appendApproach(*paths_,grid,*lot,b);
        buildings_[b.id].mesh=std::make_shared<Mesh>(city::buildingMesh(b,true,place));
    }
    if(!paths_->indices.empty()) roam.finishApproaches(*paths_);
    homes_.emplace(s,*paths_,[this,clear=std::move(streetClear)](D target){
        return clear(roam.local(city::Point(target),target.z));
    },place);
    auto insetAt=[](Point p) { return std::min({p.x+66.,85.-p.x,47.-std::abs(p.y)}); };
    auto cutDepth=[](double inset) {
        return .065+.12*glm::smoothstep(0.,3.,inset);
    };
    ground_=city::surveySurface(s);
    for(auto& v:ground_->vertices) {
        auto p=roam.local(city::Point(v.position),v.position.z);
        // The finished grade and ramps own the top surface within the cut.
        const double inset=insetAt(p);
        v.position.z-=float(cutDepth(inset));
        v.metalRough.x=float(-inset);
    }
    plants_=city::plantStreets(s,place);
    for (auto &tree:plants_.trees) {
        auto &root=tree.transform[3];
        root.z-=float(cutDepth(insetAt(roam.local(city::Point(root),root.z)))+.08);
    }
    std::erase_if(plants_.trees,[&](const auto& tree){
        auto p=roam.local(city::Point(tree.transform[3]),tree.transform[3].z);
        // Stop before the survey begins fading into the planetary surface.
        if(glm::length(glm::dvec3(tree.transform[3])-glm::dvec3(0,0,site.surveyOrigin.z)) + 10. > .8*grid.extent())
            return true;
        return std::ranges::any_of(site.district.parcels,[&](const auto& lot){
            auto b=lot.footprint;
            return p.x>b.x0-3 && p.x<b.x1+3 && p.y>b.y0-3 && p.y<b.y1+3;
        }) || (p.x>-43 && p.x<74 && std::abs(p.y)<10.);
    });
    verge_.emplace(s,*paths_,*ground_,plants_);
    ground_->finalize();
    for(auto *mesh:{&s.pavement.streets,&s.pavement.junctions,&s.pavement.sidewalks,paths_.get()})
        env::cityPaving(*mesh);
    farms_=city::farmMesh(s);
    log(LogLevel::info,std::format("[SurveyCity] layout={} buildings={} replaced={} roads={} trees={} fields={}",
        site.surveyLayout,s.buildings.size(),source_->buildings.size()-s.buildings.size(),
        s.graph.edges.size(),plants_.trees.size(),s.fields.size()));
}

void PlanetCity::attachHighways(const planet::Definition& world,const city::ContinentalNetwork& network) {
    auto links=connectHighways(world,network,place,*graded_,site_);
    const auto &site=graded_->site;
    const auto chart=planet::Tangent::at(site.candidates[*site.chosen].up*world.radius);
    highways_=city::highwayPreview(network,world,chart,city::RoadLens::District,links);
    auto &walk=graded_->pavement.sidewalks;
    for(auto &link:links) {
        const auto &n=link.ramp.front();
        auto start=city::Point(chart.local(n.position));
        auto dir=glm::normalize(city::Point(chart.local(link.ramp[1].position))-start);
        openKerb(walk,start,dir,n.halfWidth);
    }
    if(!links.empty()) walk.finalize();
    portals_=std::move(links);
    for(auto &p:portals_)
        log(LogLevel::info,std::format("[Interchange] place={} to={} street={} corridor={} join={} stations={}",
            place,p.neighbour,p.street,p.corridor,p.join,p.ramp.size()));
}

std::optional<OutboundTrip> PlanetCity::outbound(const city::ContinentalNetwork& network,
                                                unsigned streetNode,city::Id neighbour) const {
    const auto portal=std::ranges::find(portals_,neighbour,&HighwayPortal::neighbour);
    if(portal==portals_.end()) return {};
    auto streets=city::navigate(graded_->graph,streetNode,portal->junction,city::Mode::Vehicle);
    if(streets.nodes.empty()) return {};
    const auto route=std::ranges::lower_bound(network.routes,portal->corridor,{},
                                             [](const auto& r){return r.edge.id;});
    if(route==network.routes.end() || route->edge.id!=portal->corridor ||
       route->nodes.at(portal->join).position!=portal->ramp.back().position)
        throw std::logic_error("portal belongs to a different road survey");
    // Keep exactly one copy of the surveyed landing. Reversing the edge also
    // reverses the incoming segment ownership, not just the tangent vector.
    OutboundTrip trip{std::move(streets),portal->ramp};
    auto &path=trip.alignment;
    auto &nodes=route->nodes;
    const auto join=portal->join;
    const auto count=portal->fromStart ? nodes.size()-1-join : join;
    path.reserve(path.size()+count);
    for(size_t k=1;k<=count;++k) {
        const auto i=portal->fromStart ? join+k : join-k;
        auto n=nodes[i];
        if(!portal->fromStart) {
            n.tangent=-n.tangent;
            n.grade=-nodes[i+1].grade;
            n.incoming=nodes[i+1].incoming;
        }
        n.distance=portal->ramp.back().distance+std::abs(n.distance-nodes[join].distance);
        path.push_back(n);
    }
    return trip;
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
    submitInstance(f,{ground_,{}},glm::mat4(1),{&env::meadow(),1},false);
    for(auto i=first;i<f.draws.size();++i) f.draws[i].coverage.region=Coverage::Region::Interior;
    auto& pavement=graded_->pavement;
    for(auto mesh:{&pavement.streets,&pavement.junctions,&pavement.sidewalks})
        if(!mesh->indices.empty())
            submitInstance(f,{{graded_,mesh},{}},glm::mat4(1),
                           {&env::cityAtlas(),1},false);
    if(highways_) submitInstance(f,{highways_,{}},glm::mat4(1),materials,false);
    verge_->draw(f,*ground_,place);
    if(!paths_->indices.empty()) submitInstance(f,{paths_,{}},glm::mat4(1),{&env::cityAtlas(),1},false);
    if(farms_) submitInstance(f,{farms_,{}},glm::mat4(1),materials);
    plants_.draw(f);
    constexpr double range=32.;
    for(const auto& [id,lot]:homes_->lots())
        if(lot.distance(city::Point(f.eyeWorld))>range)
            submitInstance(f,buildings_.at(id),glm::mat4(1),{&env::cityAtlas(),1});
    const auto nearStart=f.draws.size();
    scene_.draw(f,*homes_,seconds,0,0,range,place);
    // The reduced street envelope is a standard mesh. Fully fitted rooms
    // and their transparent panes retain the interior pipeline.
    for(size_t i=nearStart;i<f.draws.size();++i)
        if(f.draws[i].material.model==Material::Model::Standard)
            f.draws[i].material=env::cityAtlas();
        else if(f.draws[i].material.model==Material::Model::Interior)
            bindScans(f.draws[i].material);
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
double PlanetCity::opening() const {
    const auto& state=homes_->session().homes.at(homes_->nearby());
    // Only exterior apertures contribute. The entry is always door zero.
    return std::ranges::any_of(state.windows,[](bool open){return open;}) ? 1. : state.doors.front();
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
    // Window vectors are positional. Include the aperture revision in the
    // district layout fingerprint only for surveyed indoor saves.
    d.layout=city::derive(site_.surveyLayout, 1296, 1);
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
    const auto& plan=floorPlan(id);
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
    if(d.layout==site_.surveyLayout) {
        // The old survey split long windows at partitions. Carry open
        // sashes to the nearest surviving light on that same room wall.
        auto old=*homes_->lots().at(id).building;
        old.walls.reset();
        const auto prior=city::home::layout(old,graded_->utilities,std::cref(*graded_->grid)).value();
        if(d.windows.size()!=prior.windows.size())
            throw std::invalid_argument("invalid saved original aperture count");
        state.windows.resize(plan.windows.size());
        for(size_t i=0;i<prior.windows.size();++i) {
            if(!d.windows[i]) continue;
            const auto& from=prior.windows[i];
            std::optional<size_t> target;
            double distance=std::numeric_limits<double>::infinity();
            for(size_t j=0;j<plan.windows.size();++j) {
                const auto& to=plan.windows[j];
                if(!to.operable || to.room!=from.room || to.wall!=from.wall) continue;
                const auto gap=glm::distance(from.opening.center(),to.opening.center());
                if(gap<distance) { target=j; distance=gap; }
            }
            if(target) state.windows[*target]=true;
        }
    } else {
        if(d.layout!=city::derive(site_.surveyLayout, 1296, 1) || d.windows.size()!=plan.windows.size())
            throw std::invalid_argument("world slot does not match surveyed windows");
        for(double w:d.windows) state.windows.push_back(w!=0.);
    }
    // Room air is persistent, envelope conductance and solar aperture are
    // derived from the live survey even if the sash count has not changed.
    auto fitted=city::home::initial(plan,outside);
    if(state.air.size()!=plan.rooms.size())
        throw std::invalid_argument("invalid saved room count");
    for(size_t i=0;i<state.air.size();++i) {
        state.air[i].conductance=fitted.air[i].conductance;
        state.air[i].glazing=fitted.air[i].glazing;
    }
    homes_->resume(id,vector(site_.surveyPoint(point(d.feet))),axes_*d.facing,std::move(state),outside);
    visiting_=true;
    if(floor()!=d.floor) throw std::invalid_argument("saved home floor mismatch");
}
}

namespace omg::settlement::walkable {
std::optional<StreetShot> PlanetCity::visitHome(env::Outdoor outside,std::string_view site) {
    using city::home::Purpose;
    using Q=city::Point;
    // Stable survey bookmarks. Travel is via the normal player, not a pose load.
    constexpr auto house=5951801644940649434ull;
    struct Stop { std::string_view site; city::Id address; Purpose use; };
    constexpr Stop stops[]{
        {"factory_entry",713512638011295723ull,Purpose::Workshop},
        {"factory_interior",713512638011295723ull,Purpose::Workshop},
        {"courtyard_entry",14453823251692985879ull,Purpose::Hall},
        {"courtyard_interior",14453823251692985879ull,Purpose::Hall},
        {"civic_interior",15870384524865735191ull,Purpose::Reception},
        {"steep_or_compact_entry",13580775446926742657ull,Purpose::Bedroom},
        {"compact_interior",13580775446926742657ull,Purpose::Bedroom},
        {"tower_lobby_or_upper",8536479928367288300ull,Purpose::Hall},
        {"living_room",house,Purpose::Living}, {"interior_closeup",house,Purpose::Living},
        {"bedroom",house,Purpose::Bedroom}, {"kitchen_dining",house,Purpose::Kitchen},
        {"shop_interior",62714716715079416ull,Purpose::Shop},
        {"study_or_office",house,Purpose::Study}, {"door_transition",house,Purpose::Hall}
    };
    const auto stop=std::ranges::find(stops,site,&Stop::site);
    assert(site.empty() || stop!=std::end(stops));
    for(const auto& [id,lot]:homes_->lots()) {
        if(!site.empty()) {
            if(id!=stop->address) continue;
        } else if(lot.building->use!=city::Use::Apartment && lot.building->use!=city::Use::House) continue;
        const auto& plan=floorPlan(id);
        if(plan.levels.empty()) continue;
        const auto x=plan.doors.front().closed.center().x;
        auto local=[&](D q) {
            auto pos=plan.world(q);
            return roam.local(Q(pos),pos.z);
        };
        auto p=local({x,-2.75,0});
        if(site.empty() && std::hypot(p.x,p.y)<100.) continue;
        // Follow the graded approach from the parcel's street access up to
        // the same handoff used by a live player approaching the house.
        if(!site.empty() && (site.ends_with("_entry") || site.ends_with("_interior") ||
                            site=="tower_lobby_or_upper") && site!="shop_interior") {
            const auto& parcel=*std::ranges::find(graded_->parcels,lot.building->parcel,&city::Parcel::id);
            auto street=city::home::approachStart(parcel);
            city::home::Plan outdoors;
            city::home::Collision road{outdoors,{},{},[&](Q xy){return homes_->streetHeight(xy);}};
            auto pos=D(street,road.outside(street));
            const auto end=Q(plan.world({x,-2.75,0.}));
            const int steps=int(std::ceil(glm::distance(street,end)/.03));
            for(int i=1;i<=steps;++i) {
                auto dest=glm::mix(street,end,double(i)/steps);
                pos=city::home::walk(road,pos,dest-Q(pos));
                p=roam.local(Q(pos),pos.z);
                if(glm::distance(Q(pos),dest)>.00001 || roam.blocked(p) || !roam.walk(p.x,p.y))
                    throw std::runtime_error(std::format("street approach blocked {} at step {}",id,i));
            }
        }
        const auto direction=point(glm::transpose(axes_)*D(plan.y,0));
        if(!approach(p,direction,outside) || homes_->nearby()!=id)
            throw std::runtime_error("surveyed entry apron is obstructed");
        constexpr double dt=1./60.;
        auto at=[&]{return Q(plan.local(homes_->session().feet));};
        const auto advance=[&](Q target){
            for(int i=0;i<600;++i) {
                const auto delta=target-at();
                if(glm::length(delta)<.001) return;
                step({.move=delta/(1.82*dt)},dt,outside,dt);
            }
            throw std::runtime_error(std::format("blocked survey entry {} at {},{} to {},{}",id,at().x,at().y,target.x,target.y));
        };
        auto use=[&](double turn) {
            step({.turn=turn,.tilt=-.21,.use=true},dt,outside,dt);
            for(int i=0;i<60;++i) step({},dt,outside,dt);
            if (!site.empty()) step({.turn=-turn,.tilt=.21},dt,outside,dt);
        };
        if(site.ends_with("_entry")) {
            advance({x,-2.48});
            return StreetShot{eye(),local({x,.05,.71}),1.36f};
        }
        advance({x,plan.use==city::Use::Factory ? -1.21 : -1.5});
        use(0);
        if(homes_->session().homes.at(id).doors.front()!=1.)
            throw std::runtime_error("survey entrance did not open");
        if(site=="door_transition") return std::nullopt;
        advance({x,1.65});
        if(!homes_->room()) throw std::runtime_error("survey replay did not reach the hall");
        log(LogLevel::info,std::format("[SurveyHome] entered={} rooms={} levels={}",id,plan.rooms.size(),plan.levels.size()));
        if(site.empty()) return std::nullopt;
        if (site=="courtyard_interior" || site=="tower_lobby_or_upper") {
            const auto& stair=plan.stairs.front();
            const auto mid=stair.well.center().x, foot=stair.well.lo.y-.48;
            const auto landing=std::lerp(stair.landing,stair.well.hi.y,.47);
            if(const auto& well=plan.levels.front().court) {
                advance({well->lo.x-.68,at().y});
                advance({at().x,foot});
            }
            if (plan.lift) advance({mid+.59,at().y});
            advance({mid+.59,foot});
            advance({mid+.59,landing});
            advance({mid-.59,landing});
            advance({mid-.59,foot});
            if(floor()!=1) throw std::runtime_error("incomplete gallery stair flight");
            if (const auto& well=plan.levels[1].court) {
                advance({well->center().x,foot});
                return StreetShot{local(D(at(),well->lo.z+1.57)),
                                  local(well->center()+D(.38,0.,1.42)),1.43f};
            }
            advance({mid-.59,landing});
            advance({mid+.59,landing});
            advance({mid+.59,foot});
            if(floor()!=0) throw std::runtime_error("incomplete tower stair descent");
            advance({mid+.59,1.77});
            advance({x,1.77});
            advance({x,.64});
            return StreetShot{local(D(at(),1.56)),local({mid,foot,1.20}),1.38f};
        }
        const auto room=std::ranges::find(plan.rooms,stop->use,&city::home::Room::purpose);
        if(room==plan.rooms.end()) throw std::logic_error("missing bookmarked room");
        if(room->floor) {
            const auto& stair=plan.stairs.front();
            const auto mid=stair.well.center().x, foot=stair.well.lo.y-.48;
            const auto landing=std::lerp(stair.landing,stair.well.hi.y,.47);
            if (plan.lift) advance({mid+.59,at().y});
            advance({mid+.59,foot});
            advance({mid+.59,landing});
            advance({mid-.59,landing});
            advance({mid-.59,foot});
        }
        auto &door=*std::ranges::find(plan.doors,room->id,&city::home::Door::to);
        auto q=Q(door.passage().center());
        const double side=q.x<x?-1.:1.;
        advance({x,q.y});
        if(!initiallyOpen(plan,door)) use(-side*std::numbers::pi*.5);
        advance(q+Q{side*.54,0});
        if(homes_->room()!=room->id) throw std::runtime_error("room replay missed its door");
        auto b=room->clear;
        auto lens=D(at(),b.lo.z+1.55);
        auto focus=b.center();
        focus.x+=side*.62;
        focus.z=b.lo.z+.86;
        if(site=="interior_closeup") {
            lens=glm::mix(lens,focus,.55);
            lens.z=b.lo.z+.92;
            focus.z=b.lo.z+.37;
        }
        if (site=="factory_interior" || site=="civic_interior") {
            focus=b.center();
            focus.z=site=="factory_interior"?1.54:1.12;
            return StreetShot{local(lens),local(focus),1.36f};
        }
        log(LogLevel::info,std::format("[Indoor] site={} room={} eye={:.3f},{:.3f},{:.3f}",site,room->id,lens.x,lens.y,lens.z));
        return StreetShot{local(lens),local(focus),site=="interior_closeup"?.85f:1.17f};
    }
    throw std::runtime_error("no surveyed house for replay");
}
}
