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

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <future>
#include <map>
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
    std::optional<std::uint64_t> queued;
    std::future<Payload> generation;
    double peakBuildMs{};
    unsigned prepared{};
    unsigned framesSeen{};

    explicit State(const RuntimeConfig &c)
        : config(c),district(plan(c.seed)),stream(bounds(district)),furniture(streetProps(district,c.seed)),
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
        const auto p=focus.value_or(walker.feet());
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
    void controls(const Window &window,const FrameTiming &timing) {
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
            walker.step(step,timing.fixedDelta);
            input.turn-=step.turn;input.tilt-=step.tilt;
            input.use=input.bolt=false;
        }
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
        const bool overview=config.walkableView=="overview" ||
            (config.walkableView.empty() && config.cityView!="walk");
        const bool street=config.walkableView=="street",corner=config.walkableView=="corner";
        if(window.headless()) prepare(index);
        if(corner && window.headless() && !index && !stream.metrics().loads) {
            const Point apron{16.5,-13.8,0};
            updateStream(true,apron);
            updateStream(true,apron);
        }
        else if(!overview&&!corner) controls(window,t);
        if(!overview && !corner && config.walkableView!="tour") {
            updateStream(window.headless());
            if(street && !index) updateStream(true);
        }
        frame.draws.clear();frame.lights.clear();frame.volumes.clear();
        frame.visible=frame.culled=0; frame.overlay.reset();
        const auto eye=overview?glm::vec3{15,-34,91}:street?glm::vec3{-33,-5.9f,1.60f}:corner?glm::vec3{-5.5f,-1.95f,6.4f}:vector(walker.eye());
        const auto aim=overview?glm::vec3{14,-2,2.2}:street?glm::vec3{4,1,3.8}:corner?glm::vec3{14.8f,-13.4f,1.45f}:eye+vector(walker.facing());
        frame.eyeWorld=eye;
        auto projection=glm::perspectiveRH_ZO(overview?.93f:street?1.13f:corner?.96f:1.14f,aspect,.052f,215.f);
        projection[1][1]*=-1.f;
        frame.viewProjection=projection*glm::lookAtRH(eye,aim,up);
        const bool peeking=!overview&&!street&&!corner&&walker.peeking();
        frame.equidistantHalfAngle=peeking?.97f:0.f;
        frame.sky={up,-1};frame.fog={.59f,.70f,.80f,0.f};frame.clear={.47f,.65f,.83f};
        frame.exposure=overview||street||corner?1.10f:1.19f;
        const auto sun=glm::normalize(glm::vec3{-4.2f,-5.2f,7.4f});
        auto shadow=glm::orthoRH_ZO(-55.f,55.f,-55.f,55.f,.3f,168.f);shadow[1][1]*=-1.f;
        const glm::vec3 center=overview?glm::vec3{0,3,7}:glm::vec3(eye.x,eye.y,4);
        frame.light={sun,shadow*glm::lookAtRH(center+sun*85.f,center,up),{1.f,.93f,.84f},3.6f};
        frame.draws.insert(frame.draws.end(),publicSpace.begin(),publicSpace.end());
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
        const auto owner=street||overview||corner?std::nullopt:walker.owner();
        const bool indoors=owner && walker.inside();
        if(owner) emit(parcel(*owner),indoors,true);
        for(const auto &p:district.parcels) {
            if(owner==p.id) continue;
            if(overview || (inFrustum(p,frame.viewProjection) && Stream::distanceSquared({p.id,p.origin.x,p.origin.y,
                (p.footprint.x1-p.footprint.x0)*.5,(p.footprint.y1-p.footprint.y0)*.5,p.yaw},
                eye.x,eye.y)<145.*145.)) emit(p,false,!indoors);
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
