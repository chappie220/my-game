#include "game/runtime/walkable_view.hpp"
#include "engine/hillside/model/resident_models.hpp"
#include "engine/logging/log.hpp"
#include "engine/renderer/reference_mesh.hpp"
#include "engine/renderer/visibility.hpp"
#include "game/runtime/foliage.hpp"
#include "game/runtime/highrise_view.hpp"
#include "game/runtime/hillside_view.hpp"
#include "game/runtime/home_hud_font.hpp"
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
#include <limits>
#include <span>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace omg::settlement::walkable {
namespace {
using Clock=std::chrono::steady_clock;
using Batches=std::vector<Draw>;
constexpr glm::vec3 up{0,0,1};
using Intent=city::home::Intent;
constexpr glm::vec3 studioOrigin{.37f,0,0};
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
Material paint(Finish f) {
    switch(f) {
        case Finish::Window: {
            auto m=coat({.29f,.43f,.47f},.19f);
            m.model=Material::Model::Glass; return m;
        }
        case Finish::Masonry: return coat({.73f,.68f,.56f});
        case Finish::Wood: return coat({.43f,.25f,.13f});
        case Finish::Stone: return coat({.36f,.35f,.31f});
        case Finish::Roof: return coat({.24f,.26f,.28f});
        case Finish::CafeSign: return coat({.045f,.20f,.15f});
        case Finish::StoreSign: return coat({.034f,.20f,.28f});
        case Finish::ResidenceSign: return coat({.34f,.24f,.16f});
        case Finish::OfficeSign: return coat({.15f,.19f,.22f});
        case Finish::Door: return coat({.22f,.30f,.32f},.48f);
        case Finish::Trim: return coat({.16f,.18f,.18f},.56f);
    }
    throw std::logic_error("unknown facade material");
}
std::u32string_view words(Finish f) {
    switch(f) {
        case Finish::CafeSign: return U"OM CORNER CAFE";
        case Finish::StoreSign: return U"OM CORNER MARKET";
        case Finish::ResidenceSign: return U"RESIDENCE ENTRY";
        case Finish::OfficeSign: return U"OM PLAZA";
        default:return {};
    }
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
// Canonical, normalized prototypes. Each finish/mesh pair is one
// instanced submission for all street furniture in the district.
std::shared_ptr<const Mesh> streetMesh(PropMesh kind) {
    constexpr unsigned sides=10;
    constexpr float tau=6.28318530718f;
    using Ring=std::pair<float,float>;
    std::vector<Ring> profile;
    switch(kind) {
        case PropMesh::Post: profile={{-.5f,.5f},{-.46f,.5f},{.42f,.47f},{.5f,.44f}};break;
        case PropMesh::Taper: profile={{-.5f,.34f},{-.46f,.35f},{.40f,.5f},{.5f,.48f}};break;
        case PropMesh::Crown: profile={{-.5f,.12f},{-.40f,.34f},{-.21f,.47f},{.05f,.49f},
                                         {.28f,.41f},{.42f,.26f},{.5f,.09f}};break;
        case PropMesh::Box: return std::make_shared<Mesh>(cubeMesh());
    }
    auto m=std::make_shared<Mesh>();
    const auto vertex=[&](unsigned row,unsigned side) {
        auto [z,r]=profile[row];
        const float a=tau*float(side%sides)/sides;
        if(kind==PropMesh::Crown) {
            r*=.945f+.054f*std::sin(3*a+.72f*row);
            z+=.035f*std::cos(3*a+.4f*row)*(1.f-2.f*std::abs(z));
        }
        return glm::vec3(r*std::cos(a),r*std::sin(a),z);
    };
    const auto tri=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,float light) {
        const auto n=glm::normalize(glm::cross(b-a,c-a));
        const auto t=glm::normalize(b-a);
        for(auto q:{a,b,c}) {
            m->indices.push_back(static_cast<std::uint32_t>(m->vertices.size()));
            m->vertices.push_back({q,n,glm::vec3(light),{},{q.x,q.z},{t,1.f}});
        }
    };
    for(unsigned row=0;row+1<profile.size();++row) for(unsigned side=0;side<sides;++side) {
        const auto a=vertex(row,side),b=vertex(row,side+1),c=vertex(row+1,side+1),d=vertex(row+1,side);
        const auto light=kind==PropMesh::Crown?.82f+.17f*float((row*17+side*7)%11)/10.f:1.f;
        tri(a,b,c,light);tri(a,c,d,light);
    }
    for(unsigned i=0;i<sides;++i) {
        const auto last=static_cast<unsigned>(profile.size()-1);
        tri({0,0,-.5f},vertex(0,i+1),vertex(0,i),.82f);
        tri({0,0,.5f},vertex(last,i),vertex(last,i+1),1.f);
    }
    m->finalize();
    return m;
}
Material streetPaint(PropMaterial m) {
    switch(m) {
        case PropMaterial::Metal:return coat({.089f,.102f,.104f},.48f);
        case PropMaterial::LampGlow: {
            auto color=coat({.80f,.55f,.27f},.33f);
            color.emissive={.24f,.119f,.039f};
            return color;
        }
        case PropMaterial::Bark:return coat({.20f,.108f,.055f});
        case PropMaterial::Leaves:return coat({.095f,.29f,.117f});
        case PropMaterial::Planter:return coat({.35f,.335f,.302f});
        case PropMaterial::Seat:return coat({.35f,.187f,.083f},.57f);
    }
    throw std::logic_error("unknown street finish");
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
    Plan district;
    Stream stream;
    dit::ResidentModels models;
    std::shared_ptr<const Mesh> cube=std::make_shared<Mesh>(cubeMesh());
    Batches publicSpace;
    std::vector<StreetProp> furniture;
    std::map<std::uint64_t,Batches> shells;
    std::map<std::uint64_t,Payload> live;
    Walker walker;
    Intent input{};
    Walker::Support rampSupport;
    std::optional<xiangzhou::ProfileSlot> profileSlot;
    character::Profile avatarProfile{}, draft{};
    quests::QuestManager quests;
    std::array<vehicles::Vehicle,2> cars{{
        {vehicles::Model::electric,-31.0f,-2.95f,-.056f,0.f},
        {vehicles::Model::trail,12.f,3.02f,-.056f,0.f}}};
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

    explicit State(const RuntimeConfig &c)
        : config(c),site(c.xiangzhouPlay?std::optional{xiangzhouSite(c.seed)}:std::nullopt),
          district(site?site->district:plan(c.seed)),stream(bounds(district)),furniture(streetProps(district,c.seed)),
          walker(district,[this](std::uint64_t id){
              if(auto i=live.find(id);i!=live.end()) return i->second.controls();
              return Controllers{};
          },furniture) {
        for(const auto &p:district.parcels) shell(p);
        streets();
        auto ground=districtTerrain(district);
        if(ground) publicSpace.push_back(draw(ground,coat({1,1,1})));
        streetFurniture();
        log(LogLevel::info,std::format("Walkable startup parcels={} active=0 model_requests=0",district.parcels.size()));
        if(site) {
            log(LogLevel::info,std::format("Xiangzhou survey road={} layout={} datum={:.3f}",site->surveyRoad,
                                           site->surveyLayout,site->surveyOrigin.z));
            publicSpace.push_back(draw(xiangzhou::coast(*site),coat({1,1,1})));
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
            if(view=="front" || view=="three-quarter" || view=="female" || view=="bust" || view=="full") {
                creator=true;
                draft={};
                const bool feminine=view=="female";
                draft.values[unsigned(character::Field::gender)]=feminine?-10:7;
                draft.values[unsigned(character::Field::hair)]=feminine?3:0;
                angle=view=="front"?0.:view=="full"?.14:.64;
                studioView=view=="full"?2u:view=="bust"?1u:0u;
            }
            for(unsigned i=0;i<cars.size();++i) {
                carMeshes[i]=xiangzhou::car(cars[i].model);
                if(!vehicles::support(cars[i],[&](float x,float y){return driveSurface(x,y);}))
                    throw std::runtime_error("invalid Xiangzhou parking bay");
            }
            walker.outdoorGeometry([this](double x,double y){return outdoorSupport(x,y);},[this](Point p){
                return std::ranges::any_of(cars,[&](const auto& v){
                    return vehicles::overlaps({float(p.x),float(p.y),float(p.z+.83),0,.25f,.25f,.83f},vehicles::bounds(v));
                });
            });
            walker.lookAt({-16.,-8.,1.40});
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
        std::map<Finish,std::shared_ptr<std::vector<glm::mat4>>> groups;
        for(const auto &part:exterior(p)) {
            auto &group=groups[part.finish];
            if(!group) group=std::make_shared<std::vector<glm::mat4>>();
            group->push_back(box(part.center,part.half));
            if(auto label=words(part.finish);!label.empty()) {
                auto lit=coat({.94f,.90f,.72f});
                lit.emissive={.04f,.036f,.026f};
                out.push_back(draw(sign(part,label),lit,transform));
            }
        }
        for(auto &[f,group]:groups) {
            auto mat=paint(f);
            if(f==Finish::Window) mat=coat({.25f,.36f,.42f},.27f);
            auto d=draw(cube,mat,transform);
            d.instances=group;
            out.push_back(std::move(d));
        }
    }
    void streetFurniture() {
        using BatchKey=std::pair<PropMesh,PropMaterial>;
        std::map<BatchKey,std::shared_ptr<std::vector<glm::mat4>>> transforms;
        std::map<PropMesh,std::shared_ptr<const Mesh>> meshes;
        for(const auto &asset:furniture) for(const auto &part:asset.parts) {
            auto &group=transforms[{part.mesh,part.material}];
            if(!group) group=std::make_shared<std::vector<glm::mat4>>();
            group->push_back(box(part.center,part.half));
        }
        for(const auto &[key,group]:transforms) {
            const auto &[model,finish]=key;
            auto &mesh=meshes[model];
            if(!mesh) mesh=streetMesh(model);
            auto d=draw(mesh,streetPaint(finish));
            d.instances=group;
            if(finish==PropMaterial::LampGlow) d.castsShadow=false;
            publicSpace.push_back(std::move(d));
        }
        log(LogLevel::info,std::format("Walkable street_props={} batches={}",furniture.size(),transforms.size()));
    }
    void streets() {
        auto make=[&](glm::vec3 color,std::initializer_list<std::pair<Point,Point>> pieces) {
            auto v=std::make_shared<std::vector<glm::mat4>>();
            for(const auto &[p,h]:pieces) v->push_back(box(p,h));
            auto d=draw(cube,coat(color));d.instances=v;publicSpace.push_back(std::move(d));
        };
        // Do not lay a nearly coplanar grass plane under the entire
        // asphalt ribbon; high aerial shots can quantize both to one depth.
        const auto fill=[&](double lo,double hi,double a,double b){
            if(lo<hi && a<b) make({.30f,.40f,.24f},{{{(lo+hi)/2,(a+b)/2,-.51},
              {(hi-lo)/2,(b-a)/2,.42}}});
        };
        const auto cut=districtTerrainBounds(district);
        const auto land=[&](double lo,double hi,double a,double b){
            const auto x0=std::max(lo,cut.x0),x1=std::min(hi,cut.x1);
            const auto y0=std::max(a,cut.y0),y1=std::min(b,cut.y1);
            if(x0>=x1 || y0>=y1) {fill(lo,hi,a,b);return;}
            fill(lo,x0,a,b); fill(x1,hi,a,b);
            fill(x0,x1,a,y0); fill(x0,x1,y1,b);
        };
        land(-66,district.roads.front().a.x,-47,47);
        land(district.roads.back().b.x,85,-47,47);
        for(const auto &r:district.roads) {
            const double edge=r.halfWidth+r.sidewalkWidth;
            land(r.a.x,r.b.x,-47,-edge);
            land(r.a.x,r.b.x,edge,47);
        }
        const env::Foliage foliage;
        auto trees=std::make_shared<std::vector<glm::mat4>>();
        constexpr std::array<Point,12> positions{{{-40,15,-.088},{-38,31,-.088},{-3,36,-.088},
            {34,18,-.088},{46,22,-.088},{61,17,-.088},{72,33,-.088},{-35,-21,-.088},
            {-25,-25,-.088},{-8,-25,-.088},{43,-34,-.088},{75,-31,-.088}}};
        for(std::size_t i=0;i<positions.size();++i) {
            auto m=glm::rotate(glm::translate(glm::mat4(1.f),vector(positions[i])),1.5707963f,glm::vec3{1,0,0});
            m=glm::rotate(m,.77f*i,glm::vec3{0,1,0});
            trees->push_back(glm::scale(m,glm::vec3(.67f+.077f*(i%6))));
        }
        auto treeDraw=draw(foliage.tree().mesh,coat({1,1,1}));
        treeDraw.instances=trees;
        publicSpace.push_back(std::move(treeDraw));
        for(const auto &r:district.roads) {
            const auto cx=(r.a.x+r.b.x)*.5, span=(r.b.x-r.a.x)*.5, w=r.halfWidth, s=r.sidewalkWidth;
            make({.067f,.075f,.082f},{{{cx,0,-.112},{span,w,.055}}});
            make({.52f,.50f,.46f},{{{cx,w+s*.5,-.083},{span,s*.5,.072}},
                                  {{cx,-w-s*.5,-.083},{span,s*.5,.072}}});
            make({.69f,.67f,.60f},{{{cx,w+.09,-.052},{span,.09,.045}},
                                  {{cx,-w-.09,-.052},{span,.09,.045}}});
            auto marks=std::make_shared<std::vector<glm::mat4>>();
            for(double x=r.a.x+3.;x<r.b.x-2.;x+=6.) marks->push_back(box({x,0,-.055},{1,.06,.001}));
            if(r.a.x<0) for(double x=-4.8;x<=-2.6;x+=.52) marks->push_back(box({x,0,-.053},{.145,3.75,.001}));
            if(site&&r.a.x<0.) {
                for(const Point parking:std::array<Point,3>{{{-31.,-2.95,0},{12.,3.02,0},{26.,-2.85,0}}}) {
                    for(double x:{parking.x-2.45,parking.x+2.45})
                        marks->push_back(box({x,parking.y,-.054},{.025,1.10,.001}));
                    const double lane=parking.y+(parking.y<0?1.10:-1.10);
                    marks->push_back(box({parking.x,lane,-.054},{2.45,.025,.001}));
                }
            }
            auto d=draw(cube,coat({.80f,.76f,.64f}));
            d.instances=marks; publicSpace.push_back(std::move(d));
            for(const auto &p:district.parcels) {
                if(p.approach.x<r.a.x || p.approach.x>r.b.x) continue;
                const auto side=p.approach.y>0?1.:-1.;
                const auto top=side*(w+s),facade=top+side*2.1;
                if(p.kind!=Kind::HillsideHouse) {
                    const auto h=std::min(15.,(p.footprint.x1-p.footprint.x0)*.49);
                    make({.45f,.44f,.42f},{{{p.origin.x,(top+facade)*.5,-.08},
                         {h,std::abs(facade-top)*.5,.07}}});
                } else {
                    make({.43f,.41f,.37f},{{{p.origin.x,(top+facade)*.5,-.08},
                         {1.32,std::abs(facade-top)*.5,.07}}});
                }
            }
        }
    }
    Payload build(const Parcel &p) {
        const auto start=Clock::now();
        dit::EffortScope effort(config.aiEffort);
        dit::ModelScope scope(models);
        RuntimeConfig c;
        c.seed=p.seed;
        c.highriseFloors=unsigned(p.floors);
        Payload result;
        switch(p.kind) {
            case Kind::HillsideHouse:
                c.housePlay=c.hillsideHouse=true;
                c.houseStyle=p.style;
                result.house=std::make_unique<hillside::View>(c,true);
                break;
            case Kind::HighRise:
                c.highrise=c.highrisePlay=true;
                c.highriseMode="office";
                result.high=std::make_unique<highrise::View>(c,true);
                break;
            case Kind::MixedUse:
                c.mixedUse=c.mixedPlay=true;
                result.high=std::make_unique<highrise::View>(c,true);
                break;
            case Kind::Cafe:
            case Kind::Store:
                c.shop=c.shopPlay=true;
                c.shopType=p.kind==Kind::Cafe?"cafe":"store";
                result.high=std::make_unique<highrise::View>(c,true);
                break;
        }
        result.buildMs=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        return result;
    }
    void updateStream(bool synchronous,std::optional<Point> focus={}) {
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
        stream.update(p.x,p.y,walker.owner(),onLoad,[&](std::uint64_t id){live.erase(id);},1);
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
    double outdoorSupport(double x,double y) const {
        for(const auto &r:district.roads) if(x>=r.a.x&&x<=r.b.x) {
            const auto dy=std::abs(y-r.a.y);
            if(dy<r.halfWidth) return -.057;
            if(dy<r.halfWidth+r.sidewalkWidth) return -.011;
        }
        if(x< -66.||x>85.||y< -47.||y>47.) {
            if(x<site->minX||y<site->minY||x>site->minX+site->step*(site->nx-1)||
               y>site->minY+site->step*(site->ny-1)||site->surveyedWater(x,y)>.55f)
                return std::numeric_limits<double>::quiet_NaN();
            return site->outsideHeight(x,y);
        }
        const auto b=districtTerrainBounds(district);
        if(x>=b.x0&&x<=b.x1&&y>=b.y0&&y<=b.y1) return rampSupport(x,y);
        return -.09;
    }
    std::optional<float> driveSurface(float x,float y) const {
        for(const auto &r:district.roads)
            if(x>=r.a.x&&x<=r.b.x && std::abs(y-r.a.y)<r.halfWidth-.06) return -.057f;
        return {};
    }
    bool trafficBlocked(const vehicles::Obb& obb,unsigned self) const {
        bool fits=false;
        for(const auto &r:district.roads) {
            const float half=std::abs(std::sin(obb.yaw))*obb.hx+std::abs(std::cos(obb.yaw))*obb.hy;
            if(obb.x>=r.a.x&&obb.x<=r.b.x&&std::abs(obb.y-r.a.y)+half<r.halfWidth-.07) fits=true;
        }
        if(!fits) return true;
        for(const auto &p:district.parcels)
            if(vehicles::overlaps(obb,{float(p.origin.x),float(p.origin.y),float(p.origin.z+3),0,
                  float((p.footprint.x1-p.footprint.x0)*.5),float((p.footprint.y1-p.footprint.y0)*.5),3})) return true;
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
    Point here() const {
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
        if(walker.owner()) return false;
        const auto p=walker.feet();
        for(unsigned i=0;i<cars.size();++i)
            if(near(p,{cars[i].x,cars[i].y,cars[i].z},2.24)) {driving=i;carThird=true;return true;}
        return false;
    }
    bool earlyControls(const Window& window,const FrameTiming& timing) {
        if(!site) return false;
        const auto& keys=window.input();
        const auto pressed=[&](auto key){return keys.button(key).pressed;};
        if(!keys.focused()) return creator||driving.has_value();
        if(pressed(Key::c)&&!driving) {creator=!creator;draft=avatarProfile;avatarMeshes={};}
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
                avatarProfile=draft;save();creator=config.characterCreator;avatarMeshes={};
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
            [this,i](const vehicles::Obb& o){return trafficBlocked(o,i);});
        interactQuest(false);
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
            else walker.step(step,timing.fixedDelta);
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
        (void)quests.restore({});
        walk(Kind::Cafe,"coffee-pickup");
        if(!interactQuest(true)) throw std::runtime_error("coffee pickup could not be confirmed at the bar");
        walk(Kind::MixedUse,"coffee-delivery");
        if(!interactQuest(true)||!quests.complete(quests::Quest::Coffee))
            throw std::runtime_error("coffee delivery could not be confirmed at the apartment");
        walk(Kind::HillsideHouse,"living");
        (void)quests.select(quests::Quest::Drive);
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
        (void)quests.select(quests::Quest::Office);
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
        if(config.xiangzhouView=="street") thirdPerson=true;
        if(config.xiangzhouView=="quest") {
            const auto& cafe=first(Kind::Cafe);
            if(!walker.tourParcel(cafe.id,"interior",[&]{updateStream(true);}))
                throw std::runtime_error("Xiangzhou cafe route did not pass its entry");
            const auto g=goal(quests::Target::CafeCounter);
            if(g.exact) walker.lookAt({g.point.x,g.point.y,1.22});
            log(LogLevel::info,"Xiangzhou replay reached cafe interior through its door");
        }
        if(config.xiangzhouView=="drive"){
            const auto& car=cars[0];
            if(!walker.moveTo({car.x,car.y-1.5,car.z})||!useCar()||!driving)
                throw std::runtime_error("Xiangzhou vehicle entry replay blocked");
            (void)quests.select(quests::Quest::Drive);
            for(int i=0;i<192;++i) {driveStep(.78f,0,false,1./60.);updateStream(true);}
            if(here().x<carSpawn+8.) throw std::runtime_error("Xiangzhou vehicle did not traverse the road");
            log(LogLevel::info,std::format("Xiangzhou driving replay x={:.2f} speed={:.2f}",here().x,cars[0].speed));
        }
    }
    static constexpr double carSpawn=-31.;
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
    void emitEarly(Frame& frame,bool showAvatar) {
        if(!site) return;
        if(!creator) for(unsigned i=0;i<cars.size();++i){
            const auto& c=cars[i];
            const auto pose=carPose(c);
            auto paint=coat({1,1,1},.52f);
            paint.model=Material::Model::Standard;
            frame.draws.push_back(draw(carMeshes[i].body,paint,pose));
            auto glazing=coat({.78f,.87f,.91f},.17f);
            glazing.model=Material::Model::Glass;
            frame.draws.push_back(draw(carMeshes[i].glass,glazing,pose));
        }
        if(!showAvatar&&!creator) return;
        if(creator){
            auto platform=coat({.041f,.044f,.049f});
            frame.draws.push_back(draw(cube,platform,box({.28,0,-.08},{8,5,.08})));
        } else {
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
            // Place the soles on the cabin floor and follow the vehicle on slopes.
            constexpr float seat=.235f;
            const auto cabin=glm::translate(carPose(cars[*driving]),{0,.33f,seat});
            pose=glm::rotate(cabin,-1.57079633f,up);
        } else {
            const auto forward=walker.facing();
            const float yaw=creator?float(angle):float(std::atan2(forward.y,forward.x)-1.570796326795);
            pose=glm::rotate(glm::translate(glm::mat4(1),creator?studioOrigin:vector(here())),yaw,up);
        }
        for(const auto& part:avatarMeshes.parts)
            frame.draws.push_back(draw(part.mesh,part.material,pose));
    }
    void earlyHud(Frame& frame,const Window& window) {
        const auto [w,h]=window.pixels();
        if(w<=0||h<=0) return;
        hudFont.begin();
        if(creator){
            frame.overlay=xiangzhou::creatorPanel(hudFont,unsigned(w),unsigned(h),draft,
                static_cast<character::Field>(slider),studioViews[studioView]);
            return;
        }
        std::vector<std::string> lines,hints;
        lines={"XIANGZHOU COAST",std::string(quests.name())};
        if(const auto objective=quests.objective()){
            const auto g=goal(objective->target);
            const auto p=here();
            lines.emplace_back(objective->label);
            lines.push_back(std::format("{:.0f} M  {}",std::hypot(std::hypot(p.x-g.point.x,p.y-g.point.y),p.z-g.point.z),
                g.exact?"":"TO BUILDING"));
        }else lines.emplace_back("MISSION COMPLETE");
        if(feedback>0.) lines.push_back(notice);
        if(driving) lines.push_back(std::format("{:.0f} KM/H",std::abs(cars[*driving].speed)*3.6));
        hints=help?std::vector<std::string>{"WASD MOVE / DRIVE   SHIFT RUN   SPACE BRAKE",
            "ARROWS / MOUSE DRAG LOOK   V VIEW   C CREATOR","E USE / ENTER / EXIT   F LOCK   RMB PEEPHOLE","J MISSION   H HELP"}:
            std::vector<std::string>{"J MISSION   H HELP   V VIEW"};
        frame.overlay=xiangzhou::panel(hudFont,unsigned(w),unsigned(h),lines,hints);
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
    void tick(Frame &frame,const Window &window,const FrameTiming &t,float aspect,unsigned index) {
        const bool overview=config.walkableView=="overview" || config.xiangzhouView=="aerial" ||
            (config.walkableView.empty() && config.cityView!="walk");
        const bool street=config.walkableView=="street",corner=config.walkableView=="corner";
        if(window.headless()) {prepare(index);earlyReplay();}
        if(corner && window.headless() && !index && !stream.metrics().loads) {
            const Point apron{16.5,-13.8,0};
            updateStream(true,apron);
            updateStream(true,apron);
        }
        else if(!overview&&!corner) controls(window,t);
        if(!overview && !corner && config.walkableView!="tour" && !creator) {
            updateStream(window.headless());
            if(street && !index) updateStream(true);
        }
        frame.draws.clear();frame.lights.clear();frame.volumes.clear();
        frame.visible=frame.culled=0; frame.overlay.reset();
        auto eye=overview?glm::vec3{15,-34,91}:street?glm::vec3{-33,-5.9f,1.60f}:corner?glm::vec3{-5.5f,-1.95f,6.4f}:vector(walker.eye());
        auto aim=overview?glm::vec3{14,-2,2.2}:street?glm::vec3{4,1,3.8}:corner?glm::vec3{14.8f,-13.4f,1.45f}:eye+vector(walker.facing());
        bool showAvatar=false;
        if(creator){
            if(avatarMeshes.parts.empty()) avatarMeshes=xiangzhou::avatar(*avatarModel,draft);
            const float eyeZ=avatarMeshes.eyeZ;
            const float crown=avatarMeshes.crown;
            const std::array centers{eyeZ-.008f,eyeZ-.17f,crown*.5f};
            const std::array distances{.650f,1.42f,crown*2.24f};
            const float centerZ=centers[studioView];
            verticalOffset=std::clamp(verticalOffset,.04f-centerZ,crown-centerZ);
            const float depth=studioView==0?.073f:studioView==1?.04f:0.f;
            aim=studioOrigin+up*(centerZ+verticalOffset)+depth*glm::vec3(-std::sin(angle),std::cos(angle),0);
            eye=aim+glm::vec3{0,distances[studioView]*zoom,0};
            const auto lightCenter=studioOrigin+up*eyeZ;
            auto lamp=[&](glm::vec3 offset,glm::vec3 color,float power){
                frame.lights.push_back({{lightCenter+offset,4.5f},{color,power},{0,0,0,-2.f},{}});
            };
            lamp({-1.21f,.92f,.78f},{1.f,.956f,.925f},6.15f);
            lamp({1.08f,1.07f,.12f},{.72f,.83f,1.f},1.23f);
            lamp({.86f,-.81f,.51f},{.72f,.84f,1.f},9.8f);
        }
        if(site&&!creator&&!overview&&!street&&!corner&&!walker.peeking()){
            const auto pp=here();
            const auto step=std::hypot(pp.x-frameFeet.x,pp.y-frameFeet.y);
            gait=std::fmod(gait+step*6.5,6.2831853072);
            walkWeight=std::lerp(walkWeight,std::clamp(step/std::max(.001,t.variableDelta*1.64),0.,1.),.26);
            frameFeet=pp;
            const auto forward=driving?glm::vec3(std::cos(cars[*driving].yaw),std::sin(cars[*driving].yaw),0):vector(walker.facing());
            const auto heading=glm::normalize(glm::vec3(forward.x,forward.y,0));
            if(driving){eye=vector(pp)+glm::vec3(0,0,1.39f)+heading*.37f;aim=eye+heading;}
            const bool behind=driving?carThird:thirdPerson;
            cameraMix=window.headless()?double(behind):std::lerp(cameraMix,double(behind),std::clamp(t.variableDelta*11.,0.,1.));
            const auto look=eye+heading*.72f-glm::vec3(0,0,driving?.18f:.39f);
            const auto desired=eye-heading*(driving?5.55f:2.95f)+glm::vec3(0,0,driving?1.56f:.62f);
            const auto amount=std::min(float(cameraMix),clearance(eye,desired));
            if(amount>.09f){eye=glm::mix(eye,desired,amount);aim=glm::mix(aim,look,amount);}
            showAvatar=amount>.26f;
        }
        frame.eyeWorld=eye;
        auto projection=glm::perspectiveRH_ZO(creator?.50f:overview?.93f:street?1.13f:corner?.96f:1.14f,aspect,.052f,215.f);
        projection[1][1]*=-1.f;
        // Off-axis framing leaves the turntable square to the lens beside the editor.
        if(creator&&!config.hideHud) projection[2][0]=-.32f;
        frame.viewProjection=projection*glm::lookAtRH(eye,aim,up);
        const bool peeking=!creator&&!overview&&!street&&!corner&&walker.peeking();
        frame.equidistantHalfAngle=peeking?.97f:0.f;
        frame.sky={up,-1};frame.fog={.59f,.70f,.80f,0.f};frame.clear={.47f,.65f,.83f};
        frame.exposure=overview||street||corner?1.10f:1.19f;
        const auto sun=glm::normalize(creator?glm::vec3{-.92f,1.08f,.92f}:glm::vec3{-4.2f,-5.2f,7.4f});
        // Fit the shadow texels to the subject at the current focal distance.
        const float extent=creator?.45f*glm::distance(eye,aim):55.f;
        auto shadow=glm::orthoRH_ZO(-extent,extent,-extent,extent,.3f,creator?5.f:168.f);
        shadow[1][1]*=-1.f;
        const glm::vec3 center=creator?aim:overview?glm::vec3{0,3,7}:glm::vec3(eye.x,eye.y,4);
        const auto lightView=glm::lookAtRH(center+sun*(creator?2.5f:85.f),center,up);
        frame.light={sun,shadow*lightView,{1.f,.93f,.84f},3.6f};
        if(!creator) frame.draws.insert(frame.draws.end(),publicSpace.begin(),publicSpace.end());
        else {
            frame.clear={.024f,.026f,.030f};
            frame.fog={.013f,.0145f,.0175f,0.f};
            frame.light.intensity=1.26f;
            frame.light.color={1.f,.97f,.95f};
            frame.exposure=1.04f;
        }
        emitEarly(frame,showAvatar);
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
                if(b.high) b.high->appendTo(frame,placement(p),inside);
                else b.house->appendTo(frame,placement(p),inside);
            } else {
                const auto &drawList=shells.at(p.id);
                frame.draws.insert(frame.draws.end(),drawList.begin(),drawList.end());
            }
        };
        const auto owner=street||overview||corner||driving?std::nullopt:walker.owner();
        const bool indoors=owner && walker.inside();
        if(!creator && owner) emit(parcel(*owner),indoors,true);
        for(const auto &p:district.parcels) {
            if(creator||owner==p.id) continue;
            if(overview || (inFrustum(p,frame.viewProjection) && Stream::distanceSquared({p.id,p.origin.x,p.origin.y,
                (p.footprint.x1-p.footprint.x0)*.5,(p.footprint.y1-p.footprint.y0)*.5,p.yaw},
                eye.x,eye.y)<145.*145.)) {
                bool showInterior=!indoors && !overview;
                if(site) {
                    const bool shop=p.kind==Kind::Cafe||p.kind==Kind::Store;
                    const double distance=std::hypot(eye.x-p.approach.x,eye.y-p.approach.y);
                    // Payloads can be resident up to 50m away, but their
                    // furniture and interior shadow geometry needn't enter
                    // every exterior frame, especially while driving.
                    showInterior=showInterior && (shop?distance<=15.:!driving && distance<=8.);
                }
                emit(p,false,showInterior);
            }
        }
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
            [](const Draw &d){return d.material.model!=Material::Model::Glass;});
        std::stable_sort(transparent,frame.draws.end(),[&](const Draw &a,const Draw &b) {
            const auto d=[&](const Draw &v){auto delta=glm::vec3(v.model[3])-eye;return glm::dot(delta,delta);};
            return d(a)>d(b);
        });
        if(config.cityView=="walk" && !peeking && !config.hideHud && !overview && !street && !corner) {
            const auto [w,h]=window.pixels();
            if(w>=8 && h>=8) {
                auto mark=std::make_shared<Overlay>();
                mark->patches.push_back({unsigned(w/2-3),unsigned(h/2),7,1,std::vector<std::uint32_t>(7,0xc0f9f9f9)});
                mark->patches.push_back({unsigned(w/2),unsigned(h/2-3),1,7,std::vector<std::uint32_t>(7,0xc0f9f9f9)});
                frame.overlay=std::move(mark);
            }
        }
        if(site&&!config.hideHud&&!overview&&!peeking) earlyHud(frame,window);
        if(window.headless() && framesSeen<=index) {
            const auto &m=stream.metrics();
            const auto n=models.metrics();
            log(LogLevel::info,std::format("Walkable stream frame={} loads={} unloads={} active={} peak={} models={} scratch_bytes={} peak_build_ms={:.2f}",
                 index,m.loads,m.unloads,m.resident,m.peak,n.models,n.scratchBytes,peakBuildMs));
            ++framesSeen;
        }
    }
};
View::View(const RuntimeConfig &c):state_(std::make_unique<State>(c)){}
View::~View()=default;
void View::update(Frame &f,const Window &w,const FrameTiming &t,float aspect,unsigned n){state_->tick(f,w,t,aspect,n);}
}
