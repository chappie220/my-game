#include "game/runtime/walkable_view.hpp"
#include "game/runtime/weather_fx.hpp"
#include "engine/hillside/model/resident_models.hpp"
#include "engine/logging/log.hpp"
#include "engine/renderer/reference_mesh.hpp"
#include "engine/renderer/visibility.hpp"
#include "engine/settlement/glazing.hpp"
#include "game/runtime/foliage.hpp"
#include "game/runtime/core_street.hpp"
#include "game/runtime/city_maps.hpp"
#include "game/runtime/assembled_facade.hpp"
#include "game/runtime/street_furniture.hpp"
#include "game/runtime/planet_street_sites.hpp"
#include "game/runtime/street_views.hpp"
#include "game/runtime/surface_maps.hpp"

#include "game/runtime/door_audio.hpp"
#include "game/runtime/weather_audio.hpp"
#include <cctype>
#include "game/runtime/planet_city.hpp"
#include "game/runtime/highrise_view.hpp"
#include "game/runtime/hillside_view.hpp"
#include "game/runtime/home_hud_font.hpp"
#include "game/settlement/street_crossing.hpp"
#include "game/settlement/walkable_facade.hpp"
#include "game/settlement/walkable_props.hpp"
#include "game/settlement/walkable_terrain.hpp"
#include "game/settlement/walkable_stream.hpp"
#include "game/settlement/walkable_snapshot.hpp"
#include "game/settlement/walkable_walk.hpp"
#include "game/xiangzhou/presentation.hpp"
#include "game/xiangzhou/profile.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <future>
#include <map>
#include <numbers>
#include <utility>
#include <span>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace omg::settlement::walkable {
AssembledFacade assembly(const Parcel &p,city::Id place) {
    auto style=facadeStyle(p,place);
    auto material=env::cityAtlas();
    material.baseColor=style.tint;
    return {style,lettering(p,place,Finish::CafeSign),lettering(p,place,Finish::StoreSign),
            lettering(p,place,Finish::ResidenceSign),lettering(p,place,Finish::OfficeSign),material};
}
namespace {
using Clock=std::chrono::steady_clock;
using Batches=std::vector<Draw>;
constexpr glm::vec3 up{0,0,1};
using Intent=city::home::Intent;
constexpr glm::vec3 studioOrigin{.37f,0,0};
// 40 degrees camera left, elevated 28 degrees. The shadowed directional
// component and the finite emitter share a single key budget at eye level.
constexpr glm::vec3 studioKey{-1.079f,1.285f,.892f};
constexpr float keyIrradiance=2.70f;
constexpr float shadowedKey=1.88f;
constexpr glm::vec3 keyColor{1.f,.969f,.934f};
constexpr std::array studioViews{"Face Close-Up","Bust","Full Body"};
glm::vec3 vector(Point p) { return {p.x,p.y,p.z}; }
glm::mat4 placement(const Parcel &p) {
    return glm::rotate(glm::translate(glm::mat4(1.f),vector(p.origin)),float(p.yaw),up);
}
glm::mat4 box(Point p,Point half) {
    return glm::scale(glm::translate(glm::mat4(1.f),vector(p)),2.f*vector(half));
}
Draw draw(const std::shared_ptr<const Mesh> &mesh,Material mat,glm::mat4 transform=glm::mat4(1.f)) {
    return Draw{mesh,0,static_cast<std::uint32_t>(mesh->indices.size()),true,
                mat.model!=Material::Model::Glass,transform,mat};
}
Material coat(glm::vec3 c,float rough=.85f) {
    Material m;
    m.baseColor=c;
    m.roughness=rough;
    m.model=Material::Model::Interior;
    return m;
}
// Reuse a unit box per surface. The wall shader projects mineral detail
// in metres after instancing, while panes retain the local room chart.
struct FacadeFinish {
    Material material;
    glm::vec2 surface;
};
FacadeFinish paint(Finish f,Kind kind) {
    auto stone=[](glm::vec3 color,float tag) {
        Material m=env::cladding();
        m.baseColor=color;
        return FacadeFinish{m,{0,tag}};
    };
    switch(f) {
        case Finish::Storefront:
            return {Material{}, {-1,city::glassTag(city::Use::Shop,2,city::modeledFrame)}};
        case Finish::Patio:
            return {Material{}, {-1,city::glassTag(city::Use::Apartment,1,city::modeledFrame|city::patioGlass)}};
        case Finish::Window:
        case Finish::Door: {
            if(f==Finish::Door)
                return {Material{}, {-1,city::glassTag(city::Use::Apartment,1,city::modeledFrame|city::lobbyGlass)}};
            const bool office=kind==Kind::HighRise;
            const auto use=office?city::Use::Office:city::Use::Apartment;
            return {Material{}, {-1,city::glassTag(use,office?0:1,city::modeledFrame)}};
        }
        case Finish::Masonry:
            if(kind==Kind::Cafe || kind==Kind::MixedUse) return stone({.72f,.45f,.32f},20);
            return stone({.84f,.83f,.80f},17);
        case Finish::Stone: return stone({.48f,.47f,.44f},18);
        case Finish::Trim: {
            Material m;
            m.baseColor={.064f,.073f,.079f};
            m.metallic=.66f;
            m.roughness=.34f;
            return {m,{0,19}};
        }
        case Finish::Wood: return {coat({.43f,.25f,.13f}),{}};
        case Finish::Roof: return stone({.24f,.26f,.28f},21);
        case Finish::CafeSign: return {coat({.045f,.20f,.15f}),{}};
        case Finish::StoreSign: return {coat({.034f,.20f,.28f}),{}};
        case Finish::ResidenceSign: return {coat({.34f,.24f,.16f}),{}};
        case Finish::OfficeSign: return {coat({.15f,.19f,.22f}),{}};
    }
    std::unreachable();
}
std::u32string_view words(Finish f) {
    switch(f) {
        case Finish::CafeSign: return U"OM CORNER CAFE";
        case Finish::StoreSign: return U"OM CORNER MARKET";
        case Finish::ResidenceSign: return U"RESIDENCE ENTRY";
        case Finish::OfficeSign: return U"OM PLAZA";
        case Finish::Wood: case Finish::Stone: case Finish::Masonry: case Finish::Trim:
        case Finish::Window: case Finish::Door: case Finish::Storefront:
        case Finish::Patio: case Finish::Roof: return {};
    }
    std::unreachable();
}

FacadeFinish planetPaint(Finish f,const Parcel &p,const AssembledFacade &front) {
    auto scan=[&](unsigned slot) {
        return FacadeFinish{front.panel,{-2.f,float(33+slot)}};
    };
    switch(f) {
        case Finish::Masonry: return scan(front.design.wall);
        case Finish::Stone: return scan(front.design.podium);
        case Finish::Roof: return scan(unsigned(env::CityMap::roofGravel));
        case Finish::Trim: return scan(unsigned(env::CityMap::steel));
        case Finish::Wood: return scan(unsigned(env::CityMap::timber));
        case Finish::CafeSign: return {coat(front.cafe.color),{}};
        case Finish::StoreSign: return {coat(front.store.color),{}};
        case Finish::OfficeSign: return {coat(front.office.color),{}};
        case Finish::ResidenceSign: return {coat(front.entry.color),{}};
        case Finish::Storefront: case Finish::Patio: case Finish::Window: case Finish::Door:
            return paint(f,p.kind);
    }
    std::unreachable();
}

std::shared_ptr<const Mesh> sign(const FacadePart &p,std::u32string_view label) {
    Mesh m;
    const float cell=std::min(float(1.7*p.half.x)/(6.f*label.size()),float(1.42*p.half.z)/7.f);
    for (std::size_t i=0;i<label.size();++i) {
        const auto g=city::home::hud::bitmap(label[i],7);
        for(int y=0;y<g.height;++y) for(int x=0;x<g.width;++x) if(g.coverage[y*g.width+x]) {
            auto c=vector(p.center)+glm::vec3{(6.f*(float(i)-.5f*label.size())+x+.5f)*cell,
                -float(p.half.y)-.002f,(3.5f-y)*cell};
            appendQuad(m,c,{cell,0,0},{0,0,cell},1.);
        }
    }
    m.finalize();
    return std::make_shared<Mesh>(std::move(m));
}
bool inFrustum(const Parcel &p,const glm::mat4 &vp) {
    unsigned mask=63;
    for(double x:{p.footprint.x0-.5,p.footprint.x1+.5})
        for(double y:{p.footprint.y0-10.,p.footprint.y1+10.})
            for(double z:{p.origin.z-1.,p.origin.z+std::max(7.,3.2*p.floors+2.)}) {
                const auto c=vp*glm::vec4(x,y,z,1);
                mask &= unsigned(c.x < -c.w) | (unsigned(c.x > c.w)<<1) |
                        (unsigned(c.y < -c.w)<<2) | (unsigned(c.y > c.w)<<3) |
                        (unsigned(c.z < 0.f)<<4) | (unsigned(c.z > c.w)<<5);
            }
    return !mask;
}
std::vector<Footprint> bounds(const Plan &p) {
    std::vector<Footprint> v;
    for(const auto &b:p.parcels)
        v.push_back({b.id,b.origin.x,b.origin.y,(b.footprint.x1-b.footprint.x0)*.5,
                (b.footprint.y1-b.footprint.y0)*.5,b.yaw});
    return v;
}
struct Payload {
    std::unique_ptr<highrise::View> high;
    std::unique_ptr<hillside::View> house;
    double buildMs{};
    Controllers controls() const {
        return {high?&high->motion():nullptr,house?&house->motion():nullptr};
    }
};


}

struct View::State {
    const RuntimeConfig config;
    std::optional<XiangzhouSite> site;
    std::optional<PlanetAnchor> anchor;
    std::optional<PlanetCity> cityView;
    std::optional<city::home::DoorAudio> audio;
    env::Outdoor outside;
    std::optional<env::Room> air;
    bool takeoff{}, arriving{};
    bool flightLogged{};
    float flightBlend{},flightHeight{};
    Plan district;
    WeatherFx weatherFx;
    vehicles::RoadWeather road;
    enum class Wiper { Auto, Fast, Off };
    Wiper wiper{};
    double sweep{}, streakTravel{};
    std::optional<std::uint32_t> lastFlash;
    bool capturedAudio{};
    Stream stream;
    dit::ResidentModels models;
    std::shared_ptr<const Mesh> cube=std::make_shared<Mesh>(cubeMesh());
    Batches publicSpace;
    std::optional<std::size_t> lampLens;
    std::optional<StreetShot> streetShot;
    std::vector<StreetProp> furniture;
    std::map<std::uint64_t,Batches> shells, awnings;
    std::map<std::uint64_t,Payload> live;
    Walker walker;
    Intent input{};
    std::function<double(double,double)> rampSupport;
    std::optional<xiangzhou::ProfileSlot> profileSlot;
    character::Profile avatarProfile{}, draft{};
    quests::QuestManager quests;
    std::array<vehicles::Vehicle,2> cars{{
        {vehicles::Model::electric,float(parkingBays[0].x),float(parkingBays[0].y),-.056f,0.f},
        {vehicles::Model::trail,float(parkingBays[1].x),float(parkingBays[1].y),-.056f,0.f}}};
    std::array<xiangzhou::CarMeshes,2> carMeshes{};
    std::optional<character::Model> avatarModel;
    xiangzhou::AvatarMeshes avatarMeshes{};
    city::home::hud::Font hudFont;
    unsigned studioView{};
    float zoom{1.f}, targetZoom{1.f}, verticalOffset{};
    std::optional<unsigned> driving;
    bool creator{}, thirdPerson{}, carThird{true}, help{};
    unsigned slider{}, rolls{};
    double angle{}, gait{}, walkWeight{}, feedback{}, cameraMix{};
    std::string notice;
    Point frameFeet{};
    int poseKey=-1;
    bool auditRunning{};

    std::optional<std::uint64_t> queued;
    std::future<Payload> generation;
    double peakBuildMs{};
    unsigned prepared{};
    unsigned framesSeen{};

    // Finish placement and pit cutting before Walker borrows the immutable
    // array. The neighborhood calls streetClear later, on outdoor transitions.
    std::vector<StreetProp> buildFurniture(city::Lease survey,city::Id place) {
        if(!anchor) return streetProps(district,config.seed);
        std::vector<StreetProp> result;
        cityView.emplace(*site,std::move(survey),place,config.seed,result,[this](Point p) {
            return outdoorSupport(p.x,p.y).has_value() && walker.streetClear(p);
        });
        return result;
    }

    State(const RuntimeConfig &c,std::optional<XiangzhouSite> selected,std::optional<PlanetAnchor> chart,city::Lease survey={},city::Id place={})
        : config(c),site(std::move(selected)),anchor(chart),
          district(site?site->district:plan(c.seed)),stream(bounds(district)),
          furniture(buildFurniture(std::move(survey),place)),
          walker(district,[this](std::uint64_t id){
              if(auto i=live.find(id);i!=live.end()) return i->second.controls();
              return Controllers{};
          },furniture) {
        for(const auto &p:district.parcels) shell(p);
        streets();
        publicSpace.push_back(draw(districtTerrain(district),env::meadow()));
        streetFurniture();
        if(cityView) {
            weatherFx.setShelters(district,cityView->weatherSurvey(),cityView->weatherTransform());
            streetShot=planetStreetSite(c.site);
        }
        if(c.xiangzhouView=="sky" || c.xiangzhouView=="weather" || c.xiangzhouView=="rainbow" || c.xiangzhouView=="transition-drying") {
            streetShot=skyShot(furniture,cityView->roam,anchor->localYaw(-std::numbers::pi/2.));
            if(c.xiangzhouView=="weather") streetShot->aim.z=streetShot->eye.z+.095;
        }
        if(c.xiangzhouView=="facades") streetShot=facadeShot(district,cityView->roam);
        if(c.xiangzhouView=="street-fixtures") streetShot=fixtureShot(furniture,cityView->roam);
        log(LogLevel::info,std::format("Walkable startup parcels={} active=0 model_requests=0",district.parcels.size()));
        if(site) {
            log(LogLevel::info,std::format("Xiangzhou survey road={} layout={} datum={:.3f}",site->surveyRoad,
                                           site->surveyLayout,site->surveyOrigin.z));
            if(!anchor) publicSpace.push_back(draw(xiangzhou::coast(*site),coat({1,1,1})));
            rampSupport=makeDistrictSupport(district);
            avatarModel.emplace(c.characterAsset);
            profileSlot.emplace(c.homeState,c.seed);
            const auto profile=profileSlot->load({character::randomize(c.seed).values});
            avatarProfile.values=profile.appearance;
            if(!quests.restore(profile.quests)) throw std::logic_error("invalid saved quest state");
            thirdPerson=profile.thirdPerson;
            creator=c.characterCreator||c.xiangzhouView=="creator";
            draft=avatarProfile;
            const auto& view=c.xiangzhouView;
            if(view=="skin-macro" || view=="sun-portrait" || view=="beard" || view=="front" || view=="three-quarter" || view=="female" || view=="bust" || view=="full") {
                creator=view!="sun-portrait";
                draft={};
                const bool feminine=view=="female";
                draft.values[unsigned(character::Field::gender)]=feminine?-10:7;
                draft.values[unsigned(character::Field::hair)]=feminine?3:0;
                if(view=="beard") draft.values[unsigned(character::Field::facial_hair)]=2;
                angle=view=="front"?0.:view=="beard"?.29:view=="full"?.14:.64;
                if(view=="skin-macro") {
                    angle=.33;
                    targetZoom=zoom=.40f;
                    verticalOffset=-.009f;
                }
                studioView=view=="full"?2u:view=="bust"?1u:0u;
            }
            for(unsigned i=0;i<cars.size();++i) {
                carMeshes[i]=xiangzhou::car(cars[i].model);
                if(!vehicles::support(cars[i],[&](float x,float y){return driveSurface(x,y);}))
                    throw std::runtime_error("invalid Xiangzhou parking bay");
            }
            walker.outdoorGeometry([this](double x,double y){return outdoorSupport(x,y);},[this](Point p){
                if(cityView && cityView->roam.blocked(p)) return true;
                return std::ranges::any_of(cars,[&](const auto& v){
                    return vehicles::overlaps({float(p.x),float(p.y),float(p.z+.83),0,.25f,.25f,.83f},vehicles::bounds(v));
                });
            });
            walker.lookAt(anchor?Point{-16.,-3.2,1.65}:Point{-16.,-8.,1.40});
            frameFeet=walker.feet();
        }
        if(c.walkableAudit) audit();
    }
    const Parcel &parcel(std::uint64_t id) const {
        auto i=std::ranges::find(district.parcels,id,&Parcel::id);
        if(i==district.parcels.end()) throw std::logic_error("unknown parcel ID");
        return *i;
    }
    void shell(const Parcel &p) {
        auto transform=placement(p);
        auto &out=shells[p.id];
        const auto front=cityView ? std::optional{assembly(p,cityView->place)} : std::nullopt;
        std::map<std::pair<Finish,bool>,std::shared_ptr<std::vector<glm::mat4>>> groups;
        for(const auto &part:cityView ? exterior(p,cityView->place) : exterior(p)) {
            auto &group=groups[{part.finish,part.awning}];
            if(!group) group=std::make_shared<std::vector<glm::mat4>>();
            group->push_back(box(part.center,part.half));
            if(auto label=words(part.finish);!label.empty()) {
                if(cityView) label=lettering(p,cityView->place,part.finish).text;
                auto lit=coat({.94f,.90f,.72f});
                lit.emissive={.04f,.036f,.026f};
                out.push_back(draw(sign(part,label),lit,transform));
            }
        }
        for(auto &[key,group]:groups) {
            const auto [f,awning]=key;
            const auto [mat,surface]=front ? planetPaint(f,p,*front) : paint(f,p.kind);
            auto shape=cube;
            if(surface.y!=0) {
                auto prototype=std::make_shared<Mesh>(*cube);
                for(auto& v:prototype->vertices) {
                    v.metalRough=surface;
                    if(surface.y<0) {
                        if(v.normal.z!=0) {
                            v.metalRough={0,19}; // Edge of the sealed unit.
                        } else {
                            const auto along=glm::cross(up,v.normal);
                            v.uv={glm::dot(along,v.position)+.5f,v.position.z+.5f};
                            v.tangent={along,1};
                        }
                    }
                }
                shape=prototype;
            }
            auto d=draw(shape,mat,transform);
            d.instances=group;
            if (awning) awnings[p.id].push_back(d);
            out.push_back(std::move(d));
        }
    }
    void streetFurniture() {
        const auto first=publicSpace.size();
        lampLens=cityView ? appendPlanetFixtures(publicSpace,furniture) : appendStreetFixtures(publicSpace,furniture);
        log(LogLevel::info,std::format("Walkable street_props={} batches={}",furniture.size(),publicSpace.size()-first));
    }
    void emitPublicSpace(Frame &frame) const {
        const auto first=frame.draws.size();
        frame.draws.insert(frame.draws.end(),publicSpace.begin(),publicSpace.end());
        const float demand=frame.atmosphere.weatherMotion.w;
        if (lampLens) frame.draws[first+*lampLens].material.emissive=diffuserEmission(demand);
    }
    void illuminateStreet(Frame &frame,const glm::mat4 &model) const {
        const float demand=frame.atmosphere.weatherMotion.w;
        if(demand<=0.f) return;
        // The room list is nearest first. Outdoors, reserve at most four
        // slots for the closest street fixtures, replacing the far tail.
        std::array<std::pair<float,glm::vec3>,4> spots{};
        std::size_t count=0;
        for(const auto &prop:furniture) {
            if(prop.mesh!=PropMesh::Lamp) continue;
            const auto pos=vector(prop.center)+glm::vec3{0.f,
                float(-std::copysign(lensReach,prop.center.y)),float(lensHeight-prop.half.z)};
            const auto distance=glm::distance(pos,frame.eyeWorld);
            if(distance>35.f) continue;
            std::size_t i=0;
            while(i<count && distance>=spots[i].first) ++i;
            if(i==spots.size()) continue;
            count=std::min(count+1,spots.size());
            for(auto j=count-1;j>i;--j) spots[j]=spots[j-1];
            spots[i]={distance,pos};
        }
        if(count==0) return;
        frame.lights.resize(std::min(frame.lights.size(),16-count));
        frame.volumes.resize(frame.lights.size()+count);
        for(std::size_t i=0;i<count;++i) {
            const auto at=glm::vec3(model*glm::vec4(spots[i].second,1.f));
            frame.lights.push_back({{at,15.f},{1.f,.64f,.32f,185.f*demand},
                                    {-glm::vec3(model[2]),.39f},{.83f,0.f,0.f,0.f}});
        }
    }
    void streets() {
        appendCoreStreet(publicSpace,district,site.has_value(),cityView.has_value(),furniture);
        if (cityView) return; // the survey owns all plants, including parcel setbacks
        std::vector<glm::mat4> trees;
        constexpr std::array<Point,12> positions{{{-40,15,-.088},{-38,31,-.088},{-3,36,-.088},
            {34,18,-.088},{46,22,-.088},{61,17,-.088},{72,33,-.088},{-35,-21,-.088},
            {-25,-25,-.088},{-8,-25,-.088},{43,-34,-.088},{75,-31,-.088}}};
        for(std::size_t i=0;i<positions.size();++i) {
            auto m=glm::rotate(glm::translate(glm::mat4(1.f),vector(positions[i])),1.5707963f,glm::vec3{1,0,0});
            m=glm::rotate(m,.77f*i,glm::vec3{0,1,0});
            trees.push_back(glm::scale(m,glm::vec3(.67f+.077f*(i%6))));
        }
        env::Foliage::batch(publicSpace,env::Foliage::geometry(env::Element::canopy).mesh,
                            std::move(trees),true,true);
    }
    Payload build(const Parcel &p) {
        const auto start=Clock::now();
        dit::EffortScope effort(config.aiEffort);
        dit::ModelScope scope(models);
        RuntimeConfig c;
        c.seed=p.seed;
        c.highriseFloors=unsigned(p.floors);
        Payload result;
        const auto front=cityView ? std::optional{assembly(p,cityView->place)} : std::nullopt;
        switch(p.kind) {
            case Kind::HillsideHouse:
                c.housePlay=c.hillsideHouse=true;
                c.houseStyle=p.style;
                result.house=std::make_unique<hillside::View>(c,true);
                break;
            case Kind::HighRise:
                c.highrise=c.highrisePlay=true;
                c.highriseMode="office";
                result.high=std::make_unique<highrise::View>(c,true,front);
                break;
            case Kind::MixedUse:
                c.mixedUse=c.mixedPlay=true;
                result.high=std::make_unique<highrise::View>(c,true,front);
                break;
            case Kind::Cafe:
            case Kind::Store:
                c.shop=c.shopPlay=true;
                c.shopType=p.kind==Kind::Cafe?"cafe":"store";
                result.high=std::make_unique<highrise::View>(c,true,front);
                break;
        }
        result.buildMs=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        return result;
    }
    void updateStream(bool synchronous,std::optional<Point> focus={},std::optional<city::Id> pin={}) {
        const auto p=focus.value_or(site?here():walker.feet());
        if(queued && generation.valid() && generation.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            const auto &q=parcel(*queued);
            const Footprint b{q.id,q.origin.x,q.origin.y,(q.footprint.x1-q.footprint.x0)/2,
                              (q.footprint.y1-q.footprint.y0)/2,q.yaw};
            if(Stream::distanceSquared(b,p.x,p.y)>=Stream::deactivateDistance*Stream::deactivateDistance) {
                (void)generation.get();
                queued.reset();
            }
        }
        const auto onLoad=[&](std::uint64_t id) -> bool {
            if(synchronous) {
                auto result=build(parcel(id));
                peakBuildMs=std::max(peakBuildMs,result.buildMs);
                live.emplace(id,std::move(result));
                return true;
            }
            if(generation.valid()) {
                if(generation.wait_for(std::chrono::seconds(0))!=std::future_status::ready)
                    return false;
                auto payload=generation.get();
                const bool same=queued==id;
                queued.reset();
                if(same) {
                    peakBuildMs=std::max(peakBuildMs,payload.buildMs);
                    live.emplace(id,std::move(payload));
                    return true;
                }
            }
            queued=id;
            generation=std::async(std::launch::async,[this,p=parcel(id)]{return build(p);});
            return false;
        };
        stream.update(p.x,p.y,pin?pin:walker.owner(),onLoad,[&](std::uint64_t id){live.erase(id);},1);
    }
    void audit() {
        auto list=bounds(district);
        Stream a(list);
        std::map<std::uint64_t,std::vector<char>> first;
        std::map<std::uint64_t,Payload> active;
        const auto cycle=[&](const Parcel &p) {
            auto onLoad=[&](std::uint64_t id) {
                auto data=build(parcel(id));
                Snapshot snapshot;
                if(data.high) snapshot.scene(data.high->scene()); else snapshot.scene(data.house->scene());
                if(const auto it=first.find(id);it!=first.end()) {
                    if(it->second!=snapshot.bytes) throw std::runtime_error("walkable rebuild differed byte-for-byte");
                } else first.emplace(id,std::move(snapshot.bytes));
                active.emplace(id,std::move(data));
            };
            const auto drop=[&](std::uint64_t id){active.erase(id);};
            a.update(p.origin.x,p.origin.y,std::nullopt,onLoad,drop);
            if(!a.active(p.id)||active.size()!=1) throw std::runtime_error("audit failed to load nearest parcel");
            a.update(1000,1000,std::nullopt,onLoad,drop);
            if(a.metrics().resident!=0 || !active.empty()) throw std::runtime_error("interior retained after eviction");
        };
        // Include both variants of every parcel, then 20 repeated cycles
        // rotating over all five building programs.
        for(const auto &p:district.parcels) cycle(p);
        for(std::size_t n=0;n<20;++n) cycle(district.parcels[n%district.parcels.size()]);
        const auto m=models.metrics();
        log(LogLevel::info,std::format("Walkable audit reload_pairs=20 loads={} unloads={} retained={} networks={} scratch_bytes={} byte_identical=1",
            a.metrics().loads,a.metrics().unloads,active.size(),m.models,m.scratchBytes));
    }
    std::optional<double> outdoorSupport(double x,double y) const {
        if(cityView) {
            const auto b=districtTerrainBounds(district);
            if(x>=b.x0&&x<=b.x1&&y>=b.y0&&y<=b.y1) return rampSupport(x,y);
            return cityView->roam.walk(x,y);
        }
        for(const auto &r:district.roads) if(x>=r.a.x&&x<=r.b.x) {
            const auto dy=std::abs(y-r.a.y);
            if(dy<r.halfWidth) return -.057;
            if(dy<r.halfWidth+r.sidewalkWidth)
                return -.09+frontageSection(x,r.halfWidth,r.sidewalkWidth).footwayHeight(dy);
        }
        if(x< -66.||x>85.||y< -47.||y>47.) {
            if(x<site->minX||y<site->minY||x>site->minX+site->step*(site->nx-1)||
               y>site->minY+site->step*(site->ny-1)||site->surveyedWater(x,y)>.55f)
                return std::nullopt;
            return site->outsideHeight(x,y);
        }
        const auto b=districtTerrainBounds(district);
        if(x>=b.x0&&x<=b.x1&&y>=b.y0&&y<=b.y1) return rampSupport(x,y);
        return -.09;
    }
    std::optional<float> driveSurface(float x,float y) const {
        if(cityView) return cityView->roam.drive(x,y);
        for(const auto &r:district.roads)
            if(x>=r.a.x&&x<=r.b.x && std::abs(y-r.a.y)<r.halfWidth-.06) return -.057f;
        return {};
    }
    bool trafficBlocked(const vehicles::Obb& obb,unsigned self) const {
        if(cityView) {
            if(cityView->roam.occupied(obb)) return true;
        } else {
            const float half=std::abs(std::sin(obb.yaw))*obb.hx+std::abs(std::cos(obb.yaw))*obb.hy;
            if(!std::ranges::any_of(district.roads,[&](const auto& r){
                return obb.x>=r.a.x && obb.x<=r.b.x && std::abs(obb.y-r.a.y)+half<r.halfWidth-.07;
            })) return true;
        }
        for(const auto &p:furniture)
            if(vehicles::overlaps(obb,{float(p.center.x),float(p.center.y),float(p.center.z),0,
                float(p.half.x),float(p.half.y),float(p.half.z)})) return true;
        for(unsigned i=0;i<cars.size();++i)
            if(i!=self&&vehicles::overlaps(obb,vehicles::bounds(cars[i]))) return true;
        return false;
    }
    void save() {
        if(profileSlot&&!auditRunning) profileSlot->save({avatarProfile.values,quests.snapshot(),thirdPerson});
    }
    bool sendQuest(quests::Action a,quests::Target target) {
        const auto result=quests.advance({a,target});
        if(result==quests::Result::Ignored) return false;
        feedback=3.;
        notice=result==quests::Result::Completed?"MISSION COMPLETE":"OBJECTIVE COMPLETE";
        save();
        return true;
    }
    const Parcel& first(Kind kind) const {
        const auto i=std::ranges::find(district.parcels,kind,&Parcel::kind);
        if(i==district.parcels.end()) throw std::logic_error("missing Xiangzhou quest parcel");
        return *i;
    }
    bool visiting() const { return cityView && cityView->visiting(); }
    Point eyePoint() const { return visiting()?cityView->eye():walker.eye(); }
    Point facing() const { return visiting()?cityView->facing():walker.facing(); }
    Point here() const {
        if(visiting()) return cityView->feet();
        return driving?Point{cars[*driving].x,cars[*driving].y,cars[*driving].z}:walker.feet();
    }
    static Point toWorld(const Parcel& p,highrise::Point q) {
        const auto co=std::cos(p.yaw),si=std::sin(p.yaw);
        return {p.origin.x+co*q.x-si*q.y,p.origin.y+si*q.x+co*q.y,p.origin.z+q.z};
    }
    static bool near(Point a,Point b,double r) {
        return std::hypot(a.x-b.x,a.y-b.y)<r&&std::abs(a.z-b.z)<.50;
    }
    struct Goal { Point point; std::uint64_t owner{}; bool exact{}; };
    Goal goal(quests::Target target) const {
        using T=quests::Target;
        if(target==T::CoastMarker1) return {{-12.,0.,-.057},0,true};
        if(target==T::CoastMarker2) return {{4.,0.,-.057},0,true};
        if(target==T::CoastMarker3) return {{20.,0.,-.057},0,true};
        if(target==T::ResidenceParking) return {{26.,-2.85,-.057},0,true};
        const auto &p=first(target==T::CafeCounter?Kind::Cafe:target==T::ApartmentDoor?Kind::MixedUse:Kind::HighRise);
        const auto overlay=live.find(p.id);
        if(overlay==live.end()||!overlay->second.high) return {p.approach,p.id,false};
        const auto &s=overlay->second.high->scene();
        if(target==T::CafeCounter) {
            const auto i=std::ranges::find_if(s.props,[](const auto &v){return v.asset=="cafe_bar";});
            if(i!=s.props.end()) return {toWorld(p,{i->box.center.x,i->box.center.y-i->box.half.y-.69,0.}),p.id,true};
        } else if(target==T::ApartmentDoor) {
            const auto i=std::ranges::find(s.units,2,&highrise::Unit::level);
            if(i!=s.units.end()) {
                const auto &door=s.portals.at(i->portal);
                return {toWorld(p,{door.center.x-.56*door.inward.x,door.center.y-.56*door.inward.y,door.center.z}),p.id,true};
            }
        } else if(target==T::OfficeElevator&&s.cores.size()>1) {
            const auto q=s.cores[1].lifts[0];
            return {toWorld(p,{q.x,q.y-1.08,q.z}),p.id,true};
        } else if(target==T::OfficeMeeting) {
            const auto i=std::ranges::find_if(s.rooms,[](const auto& room){return room.level==1&&room.role==highrise::Meeting;});
            if(i!=s.rooms.end()) return {toWorld(p,i->center),p.id,true};
        }
        return {p.approach,p.id,false};
    }
    bool interactQuest(bool use) {
        const auto q=quests.objective();
        if(!q) return false;
        const auto g=goal(q->target);
        if(!g.exact) return false;
        if(driving) {
            if(q->action==quests::Action::DriveThrough && near(here(),g.point,4.35))
                sendQuest(q->action,q->target);
            if(q->action==quests::Action::Park && near(here(),g.point,1.55) &&
               std::abs(cars[*driving].speed)<.20f) sendQuest(q->action,q->target);
            return false;
        }
        if(walker.owner()!=g.owner || !walker.inside()) return false;
        if(use && q->action==quests::Action::Interact && near(here(),g.point,1.22))
            return sendQuest(q->action,q->target);
        auto &h=*live.at(g.owner).high;
        const auto &m=h.motion();
        if(q->action==quests::Action::ElevatorArrived && m.floor()==1 && m.stats().rides>0)
            sendQuest(q->action,q->target);
        if(q->action==quests::Action::EnterRoom && m.floor()==1) {
            const auto f=m.feet();
            for(const auto &room:h.scene().rooms) {
                if(room.level!=1||room.role!=highrise::Meeting||!near(toWorld(parcel(g.owner),room.center),g.point,.025)) continue;
                if(std::abs(f.x-room.center.x)<room.half.x-.14&&std::abs(f.y-room.center.y)<room.half.y-.14)
                    sendQuest(q->action,q->target);
                break;
            }
        }
        return false;
    }
    bool useCar() {
        if(driving) {
            auto& v=cars[*driving];
            if(std::abs(v.speed)>.22f) return true;
            for(double side:{1.,-1.}) {
                const auto d=side*(vehicles::spec(v.model).width*.5+.44);
                if(walker.adoptOutside({v.x-std::sin(v.yaw)*d,v.y+std::cos(v.yaw)*d,v.z},v.yaw)){
                    driving.reset();return true;
                }
            }
            notice="NO ROOM TO EXIT";feedback=2.;
            return true;
        }
        if(walker.owner() || visiting()) return false;
        const auto p=walker.feet();
        for(unsigned i=0;i<cars.size();++i)
            if(near(p,{cars[i].x,cars[i].y,cars[i].z},2.24)) {driving=i;carThird=true;return true;}
        return false;
    }
    void setCreator(bool enabled) {
        creator=enabled;
        draft=avatarProfile;
        avatarMeshes={};
        input={};
    }
    bool earlyControls(const Window& window,const FrameTiming& timing) {
        if(!site) return false;
        const auto& keys=window.input();
        const auto pressed=[&](auto key){return keys.button(key).pressed;};
        if(!keys.focused()) return creator||driving.has_value();
        if(anchor && driving && pressed(Key::x))
            wiper=wiper==Wiper::Auto?Wiper::Fast:wiper==Wiper::Fast?Wiper::Off:Wiper::Auto;
        if(pressed(Key::c)&&!driving) {
            setCreator(!creator);
            return true;
        }
        if(anchor&&!creator&&!driving&&pressed(Key::o)) {
            takeoff=true;
            return true;
        }
        if(creator){
            const auto n=static_cast<unsigned>(character::Field::count);
            const auto active=character::category(static_cast<character::Field>(slider));
            if(pressed(Key::tab)||pressed(Key::rightBracket)||pressed(Key::leftBracket)){
                const auto count=unsigned(character::Category::count);
                const auto next=(unsigned(active)+(pressed(Key::leftBracket)?count-1:1))%count;
                slider=0;
                while(unsigned(character::category(static_cast<character::Field>(slider)))!=next) ++slider;
            } else if(pressed(Key::w)||pressed(Key::s)){
                const auto step=pressed(Key::w)?n-1:1;
                do { slider=(slider+step)%n; }
                while(character::category(static_cast<character::Field>(slider))!=active);
            }
            if(pressed(Key::a)||pressed(Key::d)){
                character::adjust(draft,static_cast<character::Field>(slider),pressed(Key::d)?1:-1);
                avatarMeshes={};
            }
            if(pressed(Key::r)) {draft=character::randomize(config.seed+ ++rolls);avatarMeshes={};}
            if(pressed(Key::backspace)) {draft={};avatarMeshes={};}
            if(pressed(Key::enter)) {
                avatarProfile=draft;save();setCreator(!anchor && config.characterCreator);
            }
            if(pressed(Key::v)){
                studioView=(studioView+1)%studioViews.size();
                targetZoom=zoom=1.f;
                verticalOffset=0;
            }
            const float dt=static_cast<float>(timing.variableDelta);
            targetZoom=std::clamp(targetZoom*std::exp(-keys.mouseWheel().y*.11f),.50f,2.1f);
            zoom=std::lerp(zoom,targetZoom,1.f-std::exp(-14.f*dt));
            verticalOffset+=(keys.button(Key::up).down-keys.button(Key::down).down)*dt*.55f;
            angle+=keys.dragX()*.01;
            angle+=(keys.button(Key::right).down-keys.button(Key::left).down)*timing.variableDelta*1.8;
            return true;
        }
        if(pressed(Key::v)){if(driving) carThird=!carThird;else {thirdPerson=!thirdPerson;save();}}
        if(pressed(Key::j)){quests.cycle();save();}
        if(pressed(Key::h)) help=!help;
        feedback=std::max(0.,feedback-timing.variableDelta);
        return false;
    }
    void driveStep(float throttle,float turn,bool brake,double dt) {
        if(!driving) return;
        const auto i=*driving;
        vehicles::tick(cars[i],{throttle,turn,brake},static_cast<float>(dt),
            [this](float x,float y){return driveSurface(x,y);},
            [this,i](const vehicles::Obb& o){return trafficBlocked(o,i);},road);
        interactQuest(false);
    }
    double airSeconds(double dt) const {
        return dt*(config.weatherSpeed?3600.*config.weatherSpeed:1.);
    }
    void coreClimate(double seconds) {
        if(!walker.inside()) {
            air.reset();
            return;
        }
        if(!air) {
            const auto& b=parcel(walker.owner().value()).footprint;
            const auto area=(b.x1-b.x0)*(b.y1-b.y0);
            air=env::room(area*3.,outside);
            air->occupants=1;
            air->leakage=air->volume*.18/3600.;
            air->conductance=area*1.5;
            air->glazing=.045*area;
            air->capacity=32000.*area;
        }
        air->window=.22*walker.opening();
        env::indoorStep({&*air,1},{},outside,seconds);
    }
    void walkStep(Intent step,double dt) {
        if(visiting()) {
            cityView->step(step,dt,outside,airSeconds(dt));
            const auto& home=cityView->homes();
            if(audio) for(const auto& event:home.events())
                audio->play(city::home::localize(event,home.eye(),home.session().yaw));
            if(cityView->leaving()) {
                auto dir=facing();
                if(!walker.adoptOutside(here(),std::atan2(dir.y,dir.x)))
                    throw std::logic_error("survey exit lost street support");
                auto eye=walker.eye();
                walker.lookAt({eye.x+dir.x,eye.y+dir.y,eye.z+dir.z});
                cityView->depart();
            }
            return;
        }
        walker.step(step,dt);
        if(!cityView) return;
        if(audio) for(const auto& event:walker.events()) {
            auto ear=walker.eye(),dir=walker.facing();
            audio->play(city::home::localize(event,{ear.x,ear.y,ear.z},std::atan2(dir.y,dir.x)));
        }
        coreClimate(airSeconds(dt));
        if(!walker.owner()) cityView->approach(here(),facing(),outside);
    }
    void controls(const Window &window,const FrameTiming &timing) {
        if(earlyControls(window,timing)) {input={};return;}
        const auto &keys=window.input();
        if(!keys.focused()) {input={};return;}
        const auto q=window.controls();
        const auto down=[&](auto k){return keys.button(k).down;};
        const auto drag=down(MouseButton::left)?keys.mouseMotion():Point2{};
        input.turn+=(int(down(Key::left))-int(down(Key::right)))*timing.variableDelta*1.93-drag.x*.0031;
        input.tilt+=(int(down(Key::up))-int(down(Key::down)))*timing.variableDelta*1.6-drag.y*.0031;
        input.move={q.sideways,q.forward};
        input.use|=keys.button(Key::e).pressed;
        input.bolt|=keys.button(Key::f).pressed;
        input.lookThrough=down(MouseButton::right);
        input.run=down(Key::leftShift)||down(Key::rightShift);
        for(unsigned i=0;i<timing.fixedSteps;++i) {
            auto step=input;
            step.turn/=timing.fixedSteps-i;step.tilt/=timing.fixedSteps-i;
            if(site&&step.use&&(interactQuest(true)||useCar())) step.use=false;
            if(driving) driveStep(q.forward,-q.sideways,down(Key::space),timing.fixedDelta);
            else walkStep(step,timing.fixedDelta);
            input.turn-=step.turn;input.tilt-=step.tilt;
            input.use=input.bolt=false;
            if(site) interactQuest(false);
        }
    }
    void questReplay() {
        auditRunning=true;
        const auto step=[&]{updateStream(true);interactQuest(false);};
        const auto walk=[&](Kind k,std::string_view view) {
            if(!walker.tourParcel(first(k).id,view,step)){
                const auto pos=walker.feet();
                throw std::runtime_error(std::format("Xiangzhou route blocked: {} at {:.3f}/{:.3f}/{:.3f}, owner={}",
                    view,pos.x,pos.y,pos.z,walker.owner().value_or(0)));
            }
        };
        if(!quests.restore({})) throw std::logic_error("invalid initial quests");
        walk(Kind::Cafe,"coffee-pickup");
        if(!interactQuest(true)) throw std::runtime_error("coffee pickup could not be confirmed at the bar");
        walk(Kind::MixedUse,"coffee-delivery");
        if(!interactQuest(true)||!quests.complete(quests::Quest::Coffee))
            throw std::runtime_error("coffee delivery could not be confirmed at the apartment");
        walk(Kind::HillsideHouse,"living");
        if(!quests.select(quests::Quest::Drive)) throw std::logic_error("missing Drive quest");
        // Exit along the exact recorded route before moving to the parked car.
        if(!walker.leaveBuilding(step)) throw std::runtime_error("could not exit hillside house");
        const auto& vehicle=cars[0];
        if(!walker.moveTo({walker.feet().x,-5.62,0})||!walker.moveTo({vehicle.x,-5.62,0})||
           !walker.moveTo({vehicle.x,-4.54,0})||!useCar()||!driving)
            throw std::runtime_error("could not approach road vehicle");
        for(int i=0;i<1500 && !quests.complete(quests::Quest::Drive);++i){
            const double x=here().x, speed=cars[*driving].speed;
            const bool brake=x+speed*speed/24.>25.78;
            driveStep(brake?0.f:.76f,0,brake,1./60.);
            updateStream(true);
        }
        if(!quests.complete(quests::Quest::Drive)) throw std::runtime_error("coastal checkpoint or parking not accepted");
        if(!useCar()||driving) throw std::runtime_error("could not safely exit vehicle");
        if(!quests.select(quests::Quest::Office)) throw std::logic_error("missing Office quest");
        if(!walker.moveTo({-3.72,walker.feet().y,0})||!walker.moveTo({-3.72,-5.62,0}))
            throw std::runtime_error("coastal parking to zebra return blocked");
        walk(Kind::HighRise,"inspection");
        if(!quests.complete(quests::Quest::Office))
            throw std::runtime_error("elevator and meeting-room inspection did not complete");
        log(LogLevel::info,"Xiangzhou quest replay coffee=complete office=complete drive=complete archetypes=4");
        auditRunning=false;
    }
    void earlyReplay() {
        if(!site||prepared||config.xiangzhouView.empty()) return;
        ++prepared;
        if(config.xiangzhouView=="audit") questReplay();
        if(config.xiangzhouView=="street" && !anchor) thirdPerson=true;
        if(config.xiangzhouView=="quest") {
            const auto& cafe=first(Kind::Cafe);
            if(!walker.tourParcel(cafe.id,"interior",[&]{updateStream(true);}))
                throw std::runtime_error("Xiangzhou cafe route did not pass its entry");
            const auto g=goal(quests::Target::CafeCounter);
            if(anchor && config.weather==env::WeatherKind::rainstorm)
                walker.lookAt({cafe.approach.x,cafe.approach.y,1.34});
            else if(g.exact) walker.lookAt({g.point.x,g.point.y,1.22});
            log(LogLevel::info,"Xiangzhou replay reached cafe interior through its door");
        }
        if(config.xiangzhouView=="survey-home") {
            cityView->visitHome(outside);
            frameFeet=here();
        }
        const bool wetDrive=config.xiangzhouView=="cockpit-rain" || config.xiangzhouView=="wheel-spray";
        if(wetDrive || config.xiangzhouView=="drive" || config.xiangzhouView=="roam" ||
           config.xiangzhouView=="vehicle" || config.xiangzhouView=="vehicle-side"){
            const auto& car=cars[0];
            if(!walker.moveTo({car.x,car.y-1.5,car.z})||!useCar()||!driving)
                throw std::runtime_error("Xiangzhou vehicle entry replay blocked");
            if(!quests.select(quests::Quest::Drive)) throw std::logic_error("missing Drive quest");
            if(wetDrive) {
                carThird=config.xiangzhouView=="wheel-spray";
                for(int i=0;i<300;++i) driveStep(1.f,0,false,1./60.);
                if(car.speed<=2.5f) throw std::runtime_error("weather drive replay obstructed");
                frameFeet=here();
                sweep=.22;
                log(LogLevel::info,std::format("[WeatherDrive] x={} speed={}",car.x,car.speed));
                return;
            }
            if(config.xiangzhouView!="drive") {
                for(int i=0;i<2400 && here().x<replayEnd;++i) {
                    const auto cmd=cityView->roam.cruise(car);
                    driveStep(cmd.throttle,cmd.turn,cmd.handbrake,1./60.);
                }
                if(here().x<replayEnd) throw std::runtime_error(std::format("survey drive blocked at {},{}",here().x,here().y));
                log(LogLevel::info,std::format("[SurveyDrive] x={} y={} z={} speed={}",car.x,car.y,car.z,car.speed));
                frameFeet=here();
                return;
            }
            for(int i=0;i<192;++i) {driveStep(.78f,0,false,1./60.);updateStream(true);}
            if(here().x<carSpawn+8.) throw std::runtime_error("Xiangzhou vehicle did not traverse the road");
            log(LogLevel::info,std::format("Xiangzhou driving replay x={:.2f} speed={:.2f}",here().x,cars[0].speed));
        }
    }
    static constexpr double carSpawn=parkingBays.front().x;
    float clearance(glm::vec3 from,glm::vec3 to) const {
        float cap=1.f;
        auto hit=[&](glm::vec3 center,glm::vec3 half,double yaw,double pitch=0.){
            const auto inv=glm::rotate(glm::rotate(glm::mat4(1),float(-pitch),{1,0,0}),float(-yaw),up);
            const glm::vec3 o=inv*glm::vec4(from-center,0),d=inv*glm::vec4(to-from,0);
            const auto ext=half+glm::vec3(.105f);
            float enter=0.f,exit=cap;
            for(int i=0;i<3;++i){
                if(std::abs(d[i])<1.e-6f){if(std::abs(o[i])>ext[i]) return;continue;}
                float a=(-ext[i]-o[i])/d[i],b=(ext[i]-o[i])/d[i];
                if(a>b) std::swap(a,b);
                enter=std::max(enter,a);exit=std::min(exit,b);
                if(enter>exit) return;
            }
            cap=std::min(cap,std::max(0.f,enter-.052f));
        };
        for(const auto& p:district.parcels){
            const auto v=live.find(p.id);
            if(v==live.end()){
                hit(vector(p.origin)+glm::vec3(0,0,3),{float((p.footprint.x1-p.footprint.x0)*.5),
                    float((p.footprint.y1-p.footprint.y0)*.5),3.f},p.yaw);
                continue;
            }
            auto solve=[&](const auto& b){
                if(b.solid) hit(vector(toWorld(p,b.center)),{b.half.x,b.half.y,b.half.z},p.yaw+b.yaw,b.pitch);
            };
            if(v->second.high) {
                const auto &sc=v->second.high->scene();
                for(const auto& b:sc.shell) solve(b);
                for(std::size_t i=0;i<sc.portals.size();++i) {
                    const auto &m=v->second.high->motion();
                    solve(m.leaf(i));
                    if(sc.portals[i].kind==highrise::Kind::Entrance) solve(m.leaf(i,true));
                }
                for(const auto& prop:sc.props) solve(prop.box);
            } else {
                const auto &sc=v->second.house->scene();
                for(const auto& b:sc.shell) solve(b);
                for(const auto& prop:sc.props) solve(prop.box);
            }
        }
        for(const auto& p:furniture) hit(vector(p.center),vector(p.half),0.);
        return cap;
    }
    static glm::mat4 carPose(const vehicles::Vehicle& car){
        auto transform=glm::translate(glm::mat4(1),{car.x,car.y,car.z});
        transform=glm::rotate(transform,car.yaw,up);
        transform=glm::rotate(transform,-car.pitch,{0,1,0});
        return glm::rotate(transform,car.roll,{1,0,0});
    }
    void emitEarly(Frame& frame,bool showAvatar,bool cockpit) {
        if(!site) return;
        if(!creator) for(unsigned i=0;i<cars.size();++i){
            const auto& c=cars[i];
            const auto pose=carPose(c);
            for (const auto &part : carMeshes[i].parts) {
                auto d=draw(part.mesh,part.material,pose);
                if(frame.atmosphere.windPlanet.w>0.f)
                    d.material.emissive*=.12f+1.18f*frame.atmosphere.weatherMotion.w;
                // Tinted reflections are exterior-only. Keep the glass in
                // the shadow pass when looking out through the windshield.
                d.visible=!(cockpit && driving==i && part.glazing);
                frame.draws.push_back(std::move(d));
            }
        }
        if(!showAvatar&&!creator) return;
        if(creator){
            auto platform=coat({.041f,.044f,.049f});
            frame.draws.push_back(draw(cube,platform,box({.28,0,-.08},{8,5,.08})));
        } else if(config.xiangzhouView!="sun-portrait") {
            const auto phase=static_cast<int>(32.*gait/6.2831853072);
            const auto weight=static_cast<int>(6.*walkWeight+.5);
            const auto key=driving?4096:weight*64+(weight?phase:0);
            if(avatarMeshes.parts.empty()||key!=poseKey){
                avatarMeshes=xiangzhou::avatar(*avatarModel,avatarProfile,{static_cast<float>(phase*6.2831853072/32.),
                    static_cast<float>(weight/6.),driving.has_value()});
                poseKey=key;
            }
        }
        glm::mat4 pose;
        if(driving){
            // Adjust the driving position to leave headroom under the roof.
            const auto ceiling=vehicles::spec(cars[*driving].model).height-.055f;
            const float seat=std::min(.235f,ceiling-avatarMeshes.crown);
            const auto cabin=glm::translate(carPose(cars[*driving]),{0,.33f,seat});
            pose=glm::rotate(cabin,-1.57079633f,up);
        } else {
            const auto forward=facing();
            const float yaw=(creator||config.xiangzhouView=="sun-portrait")?float(angle):float(std::atan2(forward.y,forward.x)-1.570796326795);
            pose=glm::rotate(glm::translate(glm::mat4(1),creator?studioOrigin:vector(here())),yaw,up);
        }
        for(const auto& part:avatarMeshes.parts) {
            auto core=draw(part.mesh,part.material,pose);
            frame.draws.push_back(core);
            if(part.strands) {
                core.strandFringe=true;
                core.castsShadow=false;
                frame.draws.push_back(std::move(core));
            }
        }
    }
    void presentWeather(Frame& frame,const PlanetLight& light,bool cockpit,bool indoors,
                        glm::vec3 gaze,double dt) {
        const auto& weather=light.weather;
        const float rain=static_cast<float>(weather.rainRate);
        const float hz=!driving || wiper==Wiper::Off ? 0.f : wiper==Wiper::Fast ? 1.25f :
            rain>.05f ? std::min(1.f,.25f+.025f*rain) : 0.f;
        sweep=hz>0 ? std::fmod(sweep+dt*hz,1.) : 0.;
        if(cockpit) {
            const auto& car=cars[*driving];
            const double flow=-.067+.00155*car.speed*std::abs(car.speed);
            streakTravel+=dt*flow;
            const float profile=car.model==vehicles::Model::trail?2.f:1.f;
            frame.atmosphere.cockpitWeather={profile+float(flow),hz,float(sweep),float(streakTravel)};
        }
        const auto flash=weatherFx.append(frame,weather,frame.atmosphere.weatherMotion.x,cars,light.transport);
        if(!audio && (config.captureAudio.empty() || capturedAudio)) return;
        city::home::WeatherAcousticFrame sound;
        sound.rainRate=rain;
        sound.snowRate=float(weather.snowRate);
        sound.hailRate=float(weather.hailRate);
        sound.dust=float(weather.dust);
        sound.windSpeed=std::hypot(road.windX,road.windY);
        if(sound.windSpeed>0)
            sound.windPan=std::clamp(glm::dot(glm::cross(glm::normalize(gaze),up),
                                   glm::vec3(road.windX,road.windY,0))/sound.windSpeed,-1.f,1.f);
        sound.inside=visiting()?cityView->room()!=nullptr:indoors;
        if(sound.inside) sound.opening=float(visiting()?cityView->opening():walker.opening());
        sound.cabin=cockpit;
        sound.wiping=cockpit && hz>0;
        sound.wiperPhase=float(sweep);
        sound.wiperHz=hz;
        if(flash && lastFlash!=flash->id) {
            sound.lightning=city::home::Thunder{flash->distance,flash->pan};
            lastFlash=flash->id;
        }
        if(audio) audio->update(sound);
        else {
            using enum city::home::WeatherDemo;
            const auto& demo=config.weatherAudioDemo;
            captureWeatherAudio(config.captureAudio,OMG_WEATHER_DIR,sound,
                                demo=="cafe"?Cafe:demo=="cockpit"?Cockpit:demo=="gale"?Gale:Scene);
            capturedAudio=true;
        }
    }
    void earlyHud(Frame& frame,const Window& window,const PlanetLight* light) {
        const auto [width,h]=window.pixels();
        if(width<=0||h<=0) return;
        hudFont.begin();
        if(creator){
            frame.overlay=xiangzhou::creatorPanel(hudFont,unsigned(width),unsigned(h),draft,
                static_cast<character::Field>(slider),studioViews[studioView]);
            return;
        }
        std::vector<std::string> lines,hints;
        lines={anchor?"PLANET DISTRICT":"XIANGZHOU COAST",std::string(quests.name())};
        if(const auto objective=quests.objective()){
            const auto g=goal(objective->target);
            const auto p=here();
            lines.emplace_back(objective->label);
            lines.push_back(std::format("{:.0f} M  {}",std::hypot(std::hypot(p.x-g.point.x,p.y-g.point.y),p.z-g.point.z),
                g.exact?"":"TO BUILDING"));
        }else lines.emplace_back("MISSION COMPLETE");
        if(const auto* room=visiting()?cityView->room():air?&*air:nullptr) {
            lines.push_back(std::format("OUTSIDE  {:.1f} C   {:.0f}% RH   {:.0f} W/m2",
                outside.kelvin-273.15,outside.humidity*100,outside.solar));
            lines.push_back(std::format("INSIDE     {:.1f} C   {:.0f}% RH   CO2 {:.0f} ppm",
                room->kelvin-273.15,room->humidity()*100,room->co2Ppm()));
        }
        if(feedback>0.) lines.push_back(notice);
        if(light) {
            const auto& w=light->weather;
            std::string name(env::weatherKindName(w.kind));
            for(auto& ch:name) ch=char(std::toupper(static_cast<unsigned char>(ch)));
            lines.push_back(std::format("WEATHER {} [{}]  {:.1f} C  WIND {:.1f} M/S  VIS {:.1f} KM",
                name,env::weatherTrendName(light->trend),w.temperature-273.15,glm::length(w.wind),w.visibility*.001));
        }
        if(driving) {
            lines.push_back(std::format("{:.0f} KM/H",std::abs(cars[*driving].speed)*3.6));
            if(light) {
                const char* surface=road.glaze>.05f?"BLACK ICE":road.snow>.05f?"SNOW":road.wetness>.05f?"WET":"DRY";
                lines.back()+=std::format("   {}   WIPER {} (X)",surface,
                    wiper==Wiper::Auto?"AUTO":wiper==Wiper::Fast?"FAST":"OFF");
            }
        }
        hints=help?std::vector<std::string>{"WASD MOVE / DRIVE   SHIFT RUN   SPACE BRAKE",
            "ARROWS / MOUSE DRAG LOOK   V VIEW   C CREATOR","E USE / ENTER / EXIT   F LOCK   RMB PEEPHOLE","J MISSION   H HELP"}:
            std::vector<std::string>{"J MISSION   H HELP   V VIEW"};
        if(anchor&&!driving) hints.emplace_back("O TAKE OFF");
        frame.overlay=xiangzhou::panel(hudFont,unsigned(width),unsigned(h),lines,hints);
    }
    void prepare(unsigned index) {
        if(config.walkableView!="tour" || prepared>index) return;
        const auto name=index==0?"mixed":"house";
        auto previous=walker.feet();
        std::size_t ticks{},handoffs{};
        auto owner=walker.owner();
        double maxXY{},maxRise{};
        if(!walker.tour(name,[&]{
            const auto p=walker.feet();
            maxXY=std::max(maxXY,std::hypot(p.x-previous.x,p.y-previous.y));
            maxRise=std::max(maxRise,std::abs(p.z-previous.z));
            if(owner!=walker.owner()) {++handoffs;owner=walker.owner();}
            previous=p;
            ++ticks;
            updateStream(true);
        }) || ticks==0 || maxXY>.066 || maxRise>.215)
            throw std::runtime_error(std::format("Walkable tour failed: {} (ticks={}, xy={:.4f}, rise={:.4f})",
                name,ticks,maxXY,maxRise));
        log(LogLevel::info,std::format("Walkable replay={} ticks={} handoffs={} max_xy={:.5f} max_rise={:.5f}",
            name,ticks,handoffs,maxXY,maxRise));
        const auto p=walker.feet();
        log(LogLevel::info,std::format("Walkable tour={} owner={} feet=({:.2f},{:.2f},{:.2f})",
             name,walker.owner().value_or(0),p.x,p.y,p.z));
        ++prepared;
    }
    void tick(Frame &frame,const Window &window,const FrameTiming &t,float aspect,unsigned index,
              const PlanetLight* light=nullptr,std::span<const planet::Lease> tiles={},float farPlane=215.f) {
        const bool overview=config.walkableView=="overview" || config.xiangzhouView=="aerial" ||
            (!anchor && config.walkableView.empty() && config.cityView!="walk");
        const bool street=config.walkableView=="street",corner=config.walkableView=="corner";
        if(light) {
            if(!config.headless && !audio) audio.emplace(OMG_WEATHER_DIR);
            outside=light->outside;
            const auto& w=light->weather;
            const auto wind=light->atmosphere.windPlanet;
            road={float(w.wetness),float(w.snowCover),float(w.glazeCover),wind.x,wind.y};
        }
        if(window.headless()) {
            if (cityView && planetHomeSite(config.site)) {
                if (!visiting()) streetShot=cityView->visitHome(outside,config.site);
                if (config.site=="door_transition" && index>=20 && index<120) {
                    cityView->step({.move={0,1}},1./60.,outside,1./60.);
                    if(index==119 && !cityView->room())
                        throw std::runtime_error("door transition did not reach the hall");
                }
            }
            prepare(index);
            earlyReplay();
        }
        if(light && !creator && !visiting() && walker.inside() && !air) coreClimate(airSeconds(t.fixedDelta));
        if(corner && window.headless() && !index && !stream.metrics().loads) {
            const Point apron{16.5,-13.8,0};
            updateStream(true,apron);
            updateStream(true,apron);
        }
        else if(light && config.site=="city_portal_walk") walkStep({.move={0,1}},1./60.);
        else if(!overview&&!corner&&!arriving&&!flightBlend) controls(window,t);
        if(light && !arriving && !window.input().focused() && !creator && !flightBlend) {
            if(visiting()) {
                for(unsigned i=0;i<t.fixedSteps;++i) walkStep({},t.fixedDelta);
            } else if(walker.inside()) coreClimate(airSeconds(t.fixedSteps*t.fixedDelta));
        }
        arriving=false;
        if(!overview && !corner && config.walkableView!="tour" && !creator) {
            updateStream(window.headless());
            if(street && !index) updateStream(true);
        }
        frame.draws.clear();frame.lights.clear();frame.volumes.clear();
        frame.visible=frame.culled=0; frame.overlay.reset();
        auto eye=overview?glm::vec3{15,-34,91}:street?glm::vec3{-33,-5.9f,1.60f}:corner?glm::vec3{-5.5f,-1.95f,6.4f}:vector(eyePoint());
        auto aim=overview?glm::vec3{14,-2,2.2}:street?glm::vec3{4,1,3.8}:corner?glm::vec3{14.8f,-13.4f,1.45f}:eye+vector(facing());
        bool showAvatar=false;
        const bool sunPortrait=config.xiangzhouView=="sun-portrait";
        if(creator){
            if(avatarMeshes.parts.empty()) avatarMeshes=xiangzhou::avatar(*avatarModel,draft);
            const float eyeZ=avatarMeshes.eyeZ;
            const float crown=avatarMeshes.crown;
            const std::array centers{eyeZ-.008f,eyeZ-.17f,crown*.5f};
            const std::array distances{.955f,2.07f,crown*3.29f};
            const float centerZ=centers[studioView];
            verticalOffset=std::clamp(verticalOffset,.04f-centerZ,crown-centerZ);
            const float depth=studioView==0?.073f:studioView==1?.04f:0.f;
            aim=studioOrigin+up*(centerZ+verticalOffset)+depth*glm::vec3(-std::sin(angle),std::cos(angle),0);
            eye=aim+glm::vec3{0,distances[studioView]*zoom,0};
            const auto lightCenter=studioOrigin+up*eyeZ;
            auto lamp=[&](glm::vec3 offset,glm::vec3 color,float incident){
                constexpr float radius=4.5f;
                const float d2=glm::dot(offset,offset);
                const float fade=1.f-d2/(radius*radius);
                const float power=incident*d2/(fade*fade);
                frame.lights.push_back({{lightCenter+offset,radius},{color,power},{0,0,0,-2.f},{}});
            };
            lamp(studioKey,keyColor,keyIrradiance-shadowedKey);
            lamp({1.67f,1.02f,.13f},{1.f,.90f,.82f},keyIrradiance/3.f);
            lamp({1.03f,-1.29f,.91f},{.94f,.97f,1.f},2.08f);
        }
        if(site&&!creator&&!overview&&!street&&!corner&&!walker.peeking()){
            const auto pp=here();
            const auto step=std::hypot(pp.x-frameFeet.x,pp.y-frameFeet.y);
            gait=std::fmod(gait+step*6.5,6.2831853072);
            walkWeight=std::lerp(walkWeight,std::clamp(step/std::max(.001,t.variableDelta*1.64),0.,1.),.26);
            frameFeet=pp;
            const auto forward=driving?glm::vec3(std::cos(cars[*driving].yaw),std::sin(cars[*driving].yaw),0):vector(facing());
            const auto heading=glm::normalize(glm::vec3(forward.x,forward.y,0));
            if(driving){eye=vector(pp)+glm::vec3(0,0,1.39f)+heading*.37f;aim=eye+heading;}
            const bool behind=driving?carThird:(!visiting() && thirdPerson) || config.route=="unified-handoff" ||
                config.xiangzhouView=="street";
            cameraMix=window.headless()?double(behind):std::lerp(cameraMix,double(behind),std::clamp(t.variableDelta*11.,0.,1.));
            const auto look=eye+heading*.72f-glm::vec3(0,0,driving?.18f:.39f);
            const auto desired=eye-heading*(driving?5.55f:2.95f)+glm::vec3(0,0,driving?1.56f:.62f);
            const auto amount=std::min(float(cameraMix),clearance(eye,desired));
            if(amount>.09f){eye=glm::mix(eye,desired,amount);aim=glm::mix(aim,look,amount);}
            showAvatar=amount>.26f;
            if(sunPortrait) {
                if(avatarMeshes.parts.empty()) avatarMeshes=xiangzhou::avatar(*avatarModel,draft);
                showAvatar=true;
                const auto sun=light->sunDirection;
                angle=std::atan2(-sun.x,sun.y);
                const glm::vec3 face{-std::sin(angle),std::cos(angle),0};
                aim=vector(pp)+up*(avatarMeshes.eyeZ-.008f)+.073f*face;
                eye=aim+.895f*face+.335f*glm::cross(up,face);
            }
        }
        const bool cockpit=driving && !creator && !showAvatar;
        if (cockpit) {
            const auto pose=carPose(cars[*driving]);
            eye=glm::vec3(pose*glm::vec4(carMeshes[*driving].driverEye,1));
            aim=eye+glm::vec3(pose[0]);
        }
        if(flightBlend>0.f) {
            // Ease the same local camera between the pedestrian lens and
            // the 65 m departure pose without moving the player capsule.
            const auto feet=vector(here());
            const auto f=vector(facing());
            const auto heading=glm::normalize(glm::vec3(f.x,f.y,0.f));
            const auto dip=.35f+.24f*glm::smoothstep(0.f,6.f,std::log(65.f));
            const auto away=heading*std::cos(dip)-up*std::sin(dip);
            const auto gaze=glm::mix(glm::normalize(aim-eye),away,flightBlend);
            eye=glm::mix(eye,feet+flightHeight*up,flightBlend);
            aim=eye+gaze;
        }
        const bool intersection=config.xiangzhouView=="intersection";
        const bool fixtures=config.xiangzhouView=="street-fixtures";
        if(config.xiangzhouView=="wheel-spray") {
            const auto pose=carPose(cars[*driving]);
            eye=glm::vec3(pose*glm::vec4(-4.7f,-2.15f,.88f,1));
            aim=glm::vec3(pose*glm::vec4(-.9f,0,.60f,1));
        }
        if(streetShot) {
            eye=vector(streetShot->eye);
            aim=vector(streetShot->aim);
            const bool drying=config.xiangzhouView=="transition-drying";
            if(drying || config.xiangzhouView=="rainbow") {
                // Leave the horizon in frame while centring the antisolar meridian.
                const auto sun=light->sunDirection;
                eye.z+=drying?1.f:7.f;
                aim=eye-glm::vec3(sun.x,sun.y,0.f)+(drying?.12f:.35f)*up;
            }
        } else if(intersection) {
            // Keep both stop lines in frame when the selected block changes.
            const auto x=float(cityView->roam.forwardJunction());
            eye={x+30.f,3.8f,9.f};
            aim={x+13.f,.1f,.10f};
        }
        const bool sideView = config.xiangzhouView=="vehicle-side" || config.xiangzhouView=="trail-side";
        const bool trail = config.xiangzhouView=="trail" || config.xiangzhouView=="trail-side";
        const bool vehicle = config.xiangzhouView=="vehicle" || sideView || trail;
        if (vehicle) {
            // Inspect the electric on the roam replay or the SUV in its parking bay.
            const auto &subject=cars[trail ? 1 : 0];
            const auto pose=carPose(subject);
            const float scale=vehicles::spec(subject.model).length/vehicles::spec(vehicles::Model::electric).length;
            const auto offset=sideView ? glm::vec3(1.25f,-4.54f,1.03f) : glm::vec3(3.72f,-3.02f,1.34f);
            eye=glm::vec3(pose*glm::vec4(scale*offset,1));
            aim=glm::vec3(pose*glm::vec4(.05f,0,.67f*scale,1));
        }
        frame.eyeWorld=eye;
        const float fov=streetShot?streetShot->fov:intersection?.98f:vehicle?.625f:(creator||sunPortrait)?.34f:overview?.93f:street?1.13f:corner?.96f:1.14f;
        auto projection=glm::perspectiveRH_ZO(std::lerp(fov,glm::radians(52.f),flightBlend),aspect,(config.site=="city_interchange_link" || config.site=="city_portal_aerial") ? 1.f : .052f,creator?215.f:farPlane);
        projection[1][1]*=-1.f;
        // Off-axis framing leaves the turntable square to the lens beside the editor.
        if(creator&&!config.hideHud) projection[2][0]=-.32f;
        frame.viewProjection=projection*glm::lookAtRH(eye,aim,up);
        const bool peeking=!creator&&!overview&&!street&&!corner&&walker.peeking();
        frame.equidistantHalfAngle=peeking?.97f:0.f;
        frame.atmosphere={};
        frame.sky={up,-1};frame.fog={.59f,.70f,.80f,0.f};frame.clear={.47f,.65f,.83f};
        frame.exposure=overview||street||corner?1.10f:1.19f;
        const bool planetary=light&&!creator;
        const auto sun=planetary?light->sunDirection:glm::normalize(creator?studioKey:glm::vec3{-4.2f,-5.2f,7.4f});
        // Fit the shadow texels to the subject at the current focal distance.
        const float extent=(creator||sunPortrait)?.32f*glm::distance(eye,aim):vehicle?8.f:fixtures?12.f:intersection?26.f:streetShot?32.f:driving?23.f:55.f;
        auto shadow=glm::orthoRH_ZO(-extent,extent,-extent,extent,.3f,creator?5.f:168.f);
        shadow[1][1]*=-1.f;
        const glm::vec3 center=(creator || sunPortrait || intersection || streetShot)?aim:overview?glm::vec3{0,3,7}:glm::vec3(eye.x,eye.y,4);
        const auto shadowUp=std::abs(sun.z)>.99f?glm::vec3{0,1,0}:up;
        const auto lightView=glm::lookAtRH(center+sun*(creator?2.5f:85.f),center,shadowUp);
        frame.light={sun,shadow*lightView,{1.f,.93f,.84f},3.6f};
        if(planetary) {
            frame.atmosphere=light->atmosphere;
            frame.sky=light->sky;
            frame.fog=light->fog;
            frame.clear=light->clear;
            frame.light.color=light->sunColor;
            frame.light.intensity=light->intensity;
            frame.blendSphere=cityView->coverage();
            cityView->draw(frame,t.variableDelta);
            if(window.headless() && !framesSeen) log(LogLevel::info,std::format("[SurveyDraw] lens=street layout={}",site->surveyLayout));
            if(walker.inside()) {
                frame.lights.clear();
                frame.volumes.clear();
            }
            Material surface;
            surface.roughness=.81f;
            surface.ao=.06f+.94f*glm::smoothstep(-.15f,.22f,sun.z);
            for(std::size_t i=0;i<tiles.size();++i) {
                const auto& tile=tiles[i];
                const auto model=anchor->planetTileModel(tile->origin);
                auto terrain=draw({tile,&tile->mesh},surface,model);
                terrain.climate=light->climate[i];
                terrain.coverage={1.f,1.f,Coverage::Region::Exterior};
                terrain.castsShadow=false;
                frame.draws.push_back(std::move(terrain));
            }
        }
        if(!creator) emitPublicSpace(frame);
        else {
            frame.clear={.024f,.026f,.030f};
            frame.sky.w=-2.f; // Portrait backdrop and rectangular emitters.
            frame.fog={.024f,.031f,.038f,0.f};
            frame.light.intensity=shadowedKey;
            frame.light.color=keyColor;
            frame.exposure=.98f;
        }
        emitEarly(frame,showAvatar,cockpit);
        if(site&&!creator&&quests.active()==quests::Quest::Drive) {
            if(const auto q=quests.objective()) {
                const auto marker=goal(q->target).point;
                if(q->target==quests::Target::ResidenceParking) {
                    const auto make=[&](Point p,Point h){
                        auto m=coat({.12f,.64f,.68f});m.emissive={.025f,.08f,.09f};
                        frame.draws.push_back(draw(cube,m,box(p,h)));
                    };
                    for(double x:{marker.x-2.4,marker.x+2.4}) make({x,marker.y,-.054},{.026,1.08,.001});
                    for(double y:{marker.y-1.08,marker.y+1.08}) make({marker.x,y,-.054},{2.4,.026,.001});
                } else {
                    auto m=coat({.09f,.36f,.44f});m.emissive={.06f,.23f,.27f};
                    for(double direction:{-1.,1.})
                        frame.draws.push_back(draw(cube,m,box({marker.x,marker.y+direction*3.54,1.36},{.075,.075,.29})));
                }
            }
        }
        auto emit=[&](const Parcel &p,bool inside,bool useInterior) {
            if(auto i=live.find(p.id);useInterior && i!=live.end()) {
                auto &b=i->second;
                const auto start=frame.draws.size();
                if(b.high) {
                    b.high->appendTo(frame,placement(p),inside);
                } else b.house->appendTo(frame,placement(p),inside);
                if(cityView) bindPlanetFurniture(std::span{frame.draws}.subspan(start));
                if(b.high) {
                    if (const auto a=awnings.find(p.id);a!=awnings.end())
                        frame.draws.insert(frame.draws.end(),a->second.begin(),a->second.end());
                }
            } else {
                const auto &drawList=shells.at(p.id);
                frame.draws.insert(frame.draws.end(),drawList.begin(),drawList.end());
            }
        };
        const auto owner=street||overview||corner||driving?std::nullopt:walker.owner();
        const bool indoors=owner && walker.inside();
        if(planetary && !peeking && (indoors || (visiting() && cityView->room())))
            frame.atmosphere.weatherSurface.z+=65536.f;
        if(!creator && owner) emit(parcel(*owner),indoors,flightBlend<.25f);
        for(const auto &p:district.parcels) {
            if(creator||owner==p.id) continue;
            if(overview || (inFrustum(p,frame.viewProjection) && (anchor || Stream::distanceSquared({p.id,p.origin.x,p.origin.y,
                (p.footprint.x1-p.footprint.x0)*.5,(p.footprint.y1-p.footprint.y0)*.5,p.yaw},
                eye.x,eye.y)<145.*145.))) {
                bool showInterior=!indoors && !overview;
                if(site) {
                    const bool shop=p.kind==Kind::Cafe||p.kind==Kind::Store;
                    const double distance=std::hypot(eye.x-p.approach.x,eye.y-p.approach.y);
                    // Payloads can be resident up to 50m away, but their
                    // furniture and interior shadow geometry needn't enter
                    // every exterior frame, especially while driving.
                    showInterior=showInterior && flightBlend<.25f && (shop?distance<=15.:!driving && distance<=8.);
                }
                emit(p,false,showInterior);
            }
        }
        if(planetary && !indoors && !visiting())
            illuminateStreet(frame,glm::mat4(1.f));
        if(planetary)
            presentWeather(frame,*light,cockpit,indoors,aim-eye,t.fixedSteps*t.fixedDelta);
        else if(audio) audio->update({});
        // Keep off-camera shadow casters only when they actually intersect
        // the light volume. Test instance transforms, not the prototype box.
        auto intersects=[&](const Draw &d,const glm::mat4 &vp) {
            const auto m=vp*d.model;
            if(!d.instances) return intersectsFrustum(d.mesh->bounds,m);
            return std::ranges::any_of(*d.instances,[&](const glm::mat4 &i) {
                return intersectsFrustum(d.mesh->bounds,m*i);
            });
        };
        for(auto &d:frame.draws) {
            d.visible=d.visible && intersects(d,frame.viewProjection);
            d.castsShadow=d.castsShadow && frame.shadows && intersects(d,frame.light.shadowViewProjection);
        }
        const auto before=frame.draws.size();
        std::erase_if(frame.draws,[](const Draw &d){return !d.visible&&!d.castsShadow;});
        frame.culled+=unsigned(before-frame.draws.size());
        frame.visible=unsigned(std::ranges::count_if(frame.draws,[](const Draw &d){return d.visible;}));
        const auto transparent=std::stable_partition(frame.draws.begin(),frame.draws.end(),
            [](const Draw &d){return !d.material.blended();});
        // Blend wisps over completed opaque depth, before glass and rain.
        std::stable_partition(frame.draws.begin(),transparent,[](const Draw& d){return !d.strandFringe;});
        std::stable_sort(transparent,frame.draws.end(),[&](const Draw &a,const Draw &b) {
            // The sheltered eye sees the exterior through the near panes.
            // Outside, render the near volume over transmitted room light.
            if(a.material.model!=b.material.model)
                return (a.material.model==Material::Model::Weather)==(frame.atmosphere.weatherSurface.z>=65536.f);
            const auto d=[&](const Draw &v){auto delta=glm::vec3(v.model[3])-eye;return glm::dot(delta,delta);};
            return d(a)>d(b);
        });
        if((anchor || config.cityView=="walk") && !peeking && !config.hideHud && !overview && !street && !corner) {
            const auto [w,h]=window.pixels();
            if(w>=8 && h>=8) {
                auto mark=std::make_shared<Overlay>();
                mark->patches.push_back({unsigned(w/2-3),unsigned(h/2),7,1,std::vector<std::uint32_t>(7,0xc0f9f9f9)});
                mark->patches.push_back({unsigned(w/2),unsigned(h/2-3),1,7,std::vector<std::uint32_t>(7,0xc0f9f9f9)});
                frame.overlay=std::move(mark);
            }
        }
        if(site&&!config.hideHud&&!overview&&!peeking) earlyHud(frame,window,light);
        if(window.headless() && framesSeen<=index) {
            if(const auto* zone=visiting()?cityView->room():air?&*air:nullptr)
                log(LogLevel::info,std::format("[PlanetIndoor] building={} outside_K={} indoor_K={} RH={} CO2_ppm={} hud={}",
                    visiting()?cityView->homes().nearby():walker.owner().value(),outside.kelvin,zone->kelvin,
                    zone->humidity(),zone->co2Ppm(),!config.hideHud));
            const auto &m=stream.metrics();
            const auto n=models.metrics();
            log(LogLevel::info,std::format("Walkable stream frame={} loads={} unloads={} active={} peak={} models={} scratch_bytes={} peak_build_ms={:.2f}",
                 index,m.loads,m.unloads,m.resident,m.peak,n.models,n.scratchBytes,peakBuildMs));
            ++framesSeen;
        }
    }
};
View::View(const RuntimeConfig &c)
    :state_(std::make_unique<State>(c,c.xiangzhouPlay?std::optional{xiangzhouSite(c.seed)}:std::nullopt,std::nullopt)){}
View::View(const RuntimeConfig &c,XiangzhouSite site,PlanetAnchor anchor,city::Lease survey,city::Id place,
           const planet::Definition& world,const city::ContinentalNetwork& network)
    :state_(std::make_unique<State>(c,std::move(site),anchor,std::move(survey),place)){
    auto &district=*state_->cityView;
    district.attachHighways(world,network);
    if(portalSite(c.site)) {
        auto links=district.portals();
        if(links.empty()) throw std::runtime_error("no connected portal in selected district");
        auto &ramp=std::ranges::max_element(links,{},[](const auto& link){
            return link.ramp.back().halfWidth;
        })->ramp;
        auto pos=anchor.toLocal(ramp.front().position);
        auto dir=glm::transpose(anchor.localToPlanetBasis())*ramp.front().tangent;
        auto center=glm::dvec3(pos.x,pos.y,pos.z);
        auto eye=center+dir*94.+glm::cross(dir,glm::dvec3(0,0,1))*70.+glm::dvec3(0,0,117);
        if(c.site=="city_portal_walk") {
            auto feet=center-dir*4.+glm::normalize(glm::cross(dir,glm::dvec3(0,0,1)))*1.6;
            if(!state_->walker.adoptOutside({feet.x,feet.y,feet.z},std::atan2(dir.y,dir.x)))
                throw std::runtime_error("occupied highway approach");
            state_->frameFeet=state_->walker.feet();
        } else if(c.site=="city_portal_ground") {
            auto right=glm::normalize(glm::cross(dir,glm::dvec3(0,0,1)));
            eye=center-dir*5.+right*2.+glm::dvec3(0,0,1.7);
            auto target=center+dir*18.;
            state_->streetShot=StreetShot{{eye.x,eye.y,eye.z},{target.x,target.y,target.z},1.2f};
        } else state_->streetShot=StreetShot{{eye.x,eye.y,eye.z},pos,1.05f};
    }
}
const city::Snapshot &View::pavementSurvey() const { return state_->cityView->weatherSurvey(); }
std::span<const HighwayPortal> View::portals() const { return state_->cityView->portals(); }
bool View::canExitOnFoot() const {
    return !state_->driving && !state_->visiting() && !state_->walker.owner() && !inCreator();
}
View::~View()=default;
void View::update(Frame &f,const Window &w,const FrameTiming &t,float aspect,unsigned n){state_->tick(f,w,t,aspect,n);}
void View::updateInPlanet(Frame& frame,const Window& window,const FrameTiming& timing,float aspect,unsigned index,
                          const PlanetLight& light,std::span<const planet::Lease> tiles,const planet::Definition& world) {
    // Allow a view beyond the geometric horizon even from the upper floors.
    const auto farPlane=float(std::sqrt(2.*world.radius*50.));
    if(state_->flightBlend>0.f) {
        auto p=playerPlanetPosition();
        state_->flightHeight=float(world.radius+planet::sample(world,glm::normalize(p)).height+65.-glm::length(p));
    }
    state_->tick(frame,window,timing,aspect,index,&light,tiles,farPlane);
}
glm::dvec3 View::playerPlanetPosition() const {
    return state_->anchor.value().toPlanet(state_->here());
}
double View::playerPlanetHeading() const {
    const auto& s=*state_;
    const auto f=s.facing();
    const double yaw=s.driving?s.cars[*s.driving].yaw:std::atan2(f.y,f.x);
    const auto direction=s.anchor.value().localToPlanetBasis()*glm::dvec3(std::cos(yaw),std::sin(yaw),0.);
    const auto axes=planet::Tangent::at(playerPlanetPosition()).axes;
    return std::atan2(glm::dot(direction,axes[0]),glm::dot(direction,axes[1]));
}
void View::landFromPlanet(glm::dvec3 position,double heading) {
    auto& s=*state_;
    const auto& anchor=s.anchor.value();
    const auto p=anchor.toLocal(position);
    const auto axes=planet::Tangent::at(position).axes;
    const auto facing=axes[0]*std::sin(heading)+axes[1]*std::cos(heading);
    const auto local=glm::transpose(anchor.localToPlanetBasis())*facing;
    const auto yaw=std::atan2(local.y,local.x);
    // Consume the flight-mode action once, even if the survey was resident.
    s.arriving=true;
    s.input={};
    // Preserve a room controller on a vertical round trip to the same point.
    if(s.visiting() && glm::length(glm::cross(axes[2],playerPlanetPosition()))<.001) return;
    if(s.walker.owner() && glm::length(glm::cross(axes[2],playerPlanetPosition()))<.001) {
        const auto eye=s.walker.eye();
        s.walker.lookAt({eye.x+local.x,eye.y+local.y,eye.z});
        return;
    }
    s.cityView->depart();
    s.air.reset();
    if(!s.walker.adoptOutside(p,yaw)) {
        // The flight ray may hit a roof, water, a parked car or lie beyond
        // the survey. Use the district's designated pedestrian arrival.
        if(!s.walker.adoptOutside(s.district.spawn,yaw))
            throw std::logic_error("blocked district arrival");
        log(LogLevel::info,"[PlanetUnified] landing=street-arrival");
    }
    s.frameFeet=s.walker.feet();
}
bool View::wantsTakeoff() {return std::exchange(state_->takeoff,false);}
void View::setFlightBlend(float amount) {state_->flightBlend=amount;}
bool View::inCreator() const {return state_->creator;}
void View::setCreator(bool enabled) {state_->setCreator(enabled);}
void View::capture(planet::WorldSave& save) const {
    auto& s=*state_;
    save.profile=s.avatarProfile;
    save.thirdPerson=s.thirdPerson;
    save.quests=s.quests.snapshot();
    auto& d=save.district.emplace();
    d.place=s.cityView->place;
    d.surveyUp=s.anchor->localToPlanetBasis()[2];
    d.layout=s.site->surveyLayout;
    d.cars=s.cars;
    d.driving=s.driving;
    d.carThird=s.carThird;
    if(s.visiting()) s.cityView->capture(d);
    else if(s.driving) {
        const auto& car=s.cars[*s.driving];
        d.feet={car.x,car.y,car.z};
        d.facing={std::cos(double(car.yaw)),std::sin(double(car.yaw)),0.};
    } else {
        s.walker.capture(d);
        d.air=s.air;
    }
}
void View::restore(const planet::WorldSave& save,env::Outdoor outside) {
    auto& s=*state_;
    s.avatarProfile=s.draft=save.profile;
    s.thirdPerson=save.thirdPerson;
    if(!s.quests.restore(save.quests)) throw std::logic_error("invalid verified quests");
    if(!save.district) return;
    const auto& d=*save.district;
    // Surveyed interiors validate their versioned layout in PlanetCity.
    if((d.rooms.empty() && d.layout!=s.site->surveyLayout) ||
       glm::distance(d.surveyUp,s.anchor->localToPlanetBasis()[2])>1.e-10)
        throw std::invalid_argument("world slot does not match surveyed layout");
    s.cars=d.cars;
    for(unsigned i=0;i<s.cars.size();++i) {
        auto car=s.cars[i];
        if(!vehicles::support(car,[&](float x,float y){return s.driveSurface(x,y);}) ||
           s.trafficBlocked(vehicles::bounds(car),i) || std::abs(car.z-s.cars[i].z)>.001f ||
           std::abs(car.pitch-s.cars[i].pitch)>.001f || std::abs(car.roll-s.cars[i].roll)>.001f)
            throw std::invalid_argument("invalid vehicle position in world slot");
    }
    s.carThird=d.carThird;
    s.driving=d.driving;
    if(d.driving) {
        const auto& car=d.cars[*d.driving];
        if(d.feet!=glm::dvec3(car.x,car.y,car.z) ||
           glm::distance(d.facing,glm::dvec3(std::cos(double(car.yaw)),std::sin(double(car.yaw)),0.))>1.e-6)
            throw std::invalid_argument("driver and vehicle poses disagree");
    } else if(!d.rooms.empty()) {
        s.cityView->restore(d,outside);
    } else {
        if(d.building) {
            const auto& b=s.parcel(*d.building);
            s.updateStream(true,b.origin,b.id);
        } else {
            s.updateStream(true,Point{d.feet.x,d.feet.y,d.feet.z});
        }
        s.walker.restore(d);
        if(s.walker.inside()!=d.air.has_value()) throw std::invalid_argument("saved indoor air mismatch");
        s.air=d.air;
    }
    s.frameFeet=s.here();
    s.arriving=true;
}
void View::drawFlight(Frame& f,glm::dvec3 eye) {
    auto& s=*state_;
    const auto& a=*s.anchor;
    const auto p=a.toLocal(eye);
    glm::mat4 model{glm::mat3(a.localToPlanetBasis())};
    model[3]=glm::vec4(a.originPlanet()-eye,1.);
    const auto sphere=s.cityView->coverage();
    f.blendSphere={glm::vec3(model*glm::vec4(glm::vec3(sphere),1)),sphere.w};
    for(auto& d:f.draws) d.coverage={1.f,1.f,Coverage::Region::Exterior};
    const auto first=f.draws.size();
    const auto vp=f.viewProjection,shadow=f.light.shadowViewProjection;
    f.viewProjection=vp*model;
    f.light.shadowViewProjection=shadow*model;
    f.eyeWorld=vector(p);
    s.cityView->draw(f,0.);
    if(s.config.headless && !std::exchange(s.flightLogged,true))
        log(LogLevel::info,std::format("[SurveyDraw] lens=flight layout={}",s.site->surveyLayout));
    f.lights.clear();
    f.volumes.clear();
    s.emitPublicSpace(f);
    s.illuminateStreet(f,model);
    for(const auto& [id,shell]:s.shells) f.draws.insert(f.draws.end(),shell.begin(),shell.end());
    s.emitEarly(f,false,false);
    // The reverse-depth flight pass shades exterior meshes with the planet
    // shader, including opaque distant glazing. Keep their geometry and tint.
    for(auto i=first;i<f.draws.size();++i) {
        auto& d=f.draws[i];
        d.model=model*d.model;
        d.material.model=Material::Model::Standard;
    }
    f.eyeWorld={};
    f.viewProjection=vp;
    f.light.shadowViewProjection=shadow;
}
void View::leaveDistrict() { state_->audio.reset(); }
void View::finish() {
    if(state_->generation.valid()) {
        state_->generation.get();
        state_->queued.reset();
    }
    if(state_->config.xiangzhouView!="audit" && state_->config.xiangzhouView!="drive") state_->save();
}
}
