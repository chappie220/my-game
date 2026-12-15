#include "engine/hillside/model/resident_models.hpp"
#include "game/hillside/style.hpp"
#include "game/highrise/motion.hpp"
#include "game/shop/scene.hpp"
#include "game/settlement/walkable_snapshot.hpp"
#include "game/settlement/walkable_stream.hpp"
#include "game/settlement/walkable_walk.hpp"
#include "game/vehicles/vehicles.hpp"
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define OMG_LIVE_HEAP 1
#  endif
#endif
#if defined(OMG_LIVE_HEAP) || defined(__SANITIZE_ADDRESS__)
#  include <sanitizer/allocator_interface.h>
#  define OMG_TRACK_HEAP 1
#endif

using namespace omg;
namespace w=settlement::walkable;
struct Payload {
    std::unique_ptr<highrise::Scene> unit;
    std::unique_ptr<hillside::SceneData> house;
    std::unique_ptr<highrise::Motion> highMotion;
    std::unique_ptr<hillside::Motion> houseMotion;
};

int main(int argc,char **argv) try {
    if(argc!=2 && !(argc==3&&std::string_view(argv[2])=="drive"))
        throw std::runtime_error("expected assets directory and optional drive scenario");
    const bool drive=argc==3;
    const dit::EffortScope effort(drive?dit::Effort::Low:dit::Effort::High);
    const std::filesystem::path assets=argv[1];
    const auto seed=drive?74821u:4u;
    const auto p=w::plan(seed);
    const auto props=w::streetProps(p,seed);
    if(!w::streetPropValid(p,props)) throw std::runtime_error("invalid street furniture geometry");
    // A synthetic street obstruction tests the same collision resolver as
    // the authored props, independently of a building controller.
    auto barrier=w::StreetProp{{p.spawn.x+1.,p.spawn.y,.5},{.24,.26,.5},
        {{{p.spawn.x+1.,p.spawn.y,.5},{.24,.26,.5},w::PropMesh::Box,w::PropMaterial::Metal}}};
    w::Walker blocked(p,[](auto){return w::Controllers{};},std::span(&barrier,1));
    if(blocked.moveTo({p.spawn.x+2.,p.spawn.y,0}) ||
       blocked.feet().x>=p.spawn.x+.51)
        throw std::runtime_error("outdoor prop collision missed");
    dit::ResidentModels models;
    std::vector<w::Footprint> boxes;
    for(const auto &r:p.parcels)
        boxes.push_back({r.id,r.origin.x,r.origin.y,(r.footprint.x1-r.footprint.x0)/2,
                         (r.footprint.y1-r.footprint.y0)/2,r.yaw});
    w::Stream state(boxes);
    std::map<std::uint64_t,std::vector<char>> snapshots;
    std::map<std::uint64_t,std::shared_ptr<Payload>> active;
    std::weak_ptr<Payload> leased;
    const auto make=[&](std::uint64_t id) {
        const auto it=std::ranges::find(p.parcels,id,&w::Parcel::id);
        if(it==p.parcels.end()) throw std::logic_error("missing parcel");
        const auto &r=*it;
        auto a=std::make_shared<Payload>();
        dit::ModelScope slot(models);
        if(r.kind==w::Kind::HillsideHouse) {
            a->house=std::make_unique<hillside::SceneData>(hillside::generate(r.seed,assets/"hillside"));
            hillside::dress(*a->house,hillside::parseStyle(r.style));
            a->houseMotion=std::make_unique<hillside::Motion>(*a->house);
        } else {
            if(r.kind==w::Kind::Cafe || r.kind==w::Kind::Store) {
                auto shop=shop::generate(r.kind==w::Kind::Cafe?shop::Type::Cafe:shop::Type::Store,r.seed,assets);
                shop::validate(shop);
                a->unit=std::make_unique<highrise::Scene>(std::move(shop.scene));
            } else {
                const bool mixed=r.kind==w::Kind::MixedUse;
                a->unit=std::make_unique<highrise::Scene>(highrise::generate(
                        mixed?highrise::Mode::Apartment:highrise::Mode::Office,r.floors,r.seed,assets,{},mixed));
            }
            a->highMotion=std::make_unique<highrise::Motion>(*a->unit);
        }
        w::Snapshot snapshot;
        if(a->unit) snapshot.scene(*a->unit);else snapshot.scene(*a->house);
        if(auto i=snapshots.find(id);i!=snapshots.end()) {
            if(i->second!=snapshot.bytes) throw std::runtime_error("geometry changed across activation");
        } else snapshots.emplace(id,std::move(snapshot.bytes));
        leased=a;
        if(!active.emplace(id,std::move(a)).second) throw std::runtime_error("payload was already active");
    };
    const auto drop=[&](std::uint64_t id){active.erase(id);};
    if(drive) {
        const auto support=[&](float x,float y)->std::optional<float>{
            for(const auto& road:p.roads)
                if(x>=road.a.x&&x<=road.b.x&&std::abs(y)<road.halfWidth-.15) return -.057f;
            return {};
        };
        const auto obstacle=[&](const vehicles::Obb& car){
            for(const auto& prop:props)
                if(vehicles::overlaps(car,{float(prop.center.x),float(prop.center.y),float(prop.center.z),0,
                    float(prop.half.x),float(prop.half.y),float(prop.half.z)})) return true;
            return false;
        };
        std::array<std::size_t,3> heap{};
        for(unsigned lap=0;lap<heap.size();++lap){
            vehicles::Vehicle car{vehicles::Model::electric,-37.f,-1.85f};
            if(!vehicles::support(car,support)) throw std::runtime_error("car spawned off the roadway");
            bool turned=false;
            for(int tick=0;tick<4200;++tick){
                if(car.x>=66.f) turned=true;
                const auto throttle=turned?-.92f:.92f;
                if(!vehicles::tick(car,{throttle,0.f,false},1.f/60.f,support,obstacle))
                    throw std::runtime_error("car left the verified drive lane");
                state.update(car.x,car.y,std::nullopt,make,drop);
                if(turned&&car.x<=-37.) break;
            }
            if(!turned||car.x> -37.) throw std::runtime_error("vehicle did not return from far road");
            state.update(1000.,1000.,std::nullopt,make,drop);
            if(!active.empty()||!leased.expired()||state.metrics().resident!=0)
                throw std::runtime_error("vehicle route retained unloaded interiors");
#ifdef OMG_TRACK_HEAP
            heap[lap]=__sanitizer_get_current_allocated_bytes();
#endif
        }
        if(snapshots.size()!=p.parcels.size()||state.metrics().peak>5||
           state.metrics().loads!=state.metrics().unloads)
            throw std::runtime_error("vehicle stream missed a parcel, resident limit, or eviction");
#ifdef OMG_TRACK_HEAP
        if(heap[0]!=heap[1]||heap[0]!=heap[2])
            throw std::runtime_error("ASan live heap grew after repeat drive and drain");
#endif
        std::cout<<"PASS xiangzhou driving laps=3 actual_loads="<<state.metrics().loads
                 <<" actual_evictions="<<state.metrics().unloads<<" peaks="<<state.metrics().peak
                 <<" deterministic_payloads=1";
#ifdef OMG_TRACK_HEAP
        std::cout<<" live_heap="<<heap[0]<<" after="<<heap[2]<<" delta=0";
#endif
        std::cout<<'\n';
        return 0;
    }
    std::size_t warmHeap{}, retainedHeap{};
    if(models.metrics().models!=0) throw std::logic_error("some inference eagerly initialized");
    for(std::size_t i=0;i<20+p.parcels.size();++i) {
        const auto &r=p.parcels[i%p.parcels.size()];
        state.update(r.origin.x,r.origin.y,std::nullopt,make,drop);
        if(!state.active(r.id)||active.size()!=1||leased.expired())
            throw std::runtime_error("activation has incomplete payload");
        state.update(1000,1000,std::nullopt,make,drop);
        if(!active.empty()||!leased.expired()||state.metrics().resident!=0)
            throw std::runtime_error("streamed scene/controlling payload retained after eviction");
#ifdef OMG_TRACK_HEAP
        retainedHeap=__sanitizer_get_current_allocated_bytes();
        if(i+1==p.parcels.size()) warmHeap=retainedHeap;
        if(i>=p.parcels.size() && retainedHeap!=warmHeap)
            throw std::runtime_error("ASan retained heap changed post-eviction: "+
                std::to_string(warmHeap)+" -> "+std::to_string(retainedHeap));
#endif
    }
#ifdef OMG_TRACK_HEAP
    std::cout<<"ASan live_heap_baseline="<<warmHeap<<" live_heap_after="<<retainedHeap
             <<" retained_delta_bytes=0 cycles=20 (no output before allocator samples)\n";
#else
    (void)warmHeap;
    (void)retainedHeap;
#endif
    if(models.metrics().models!=3) throw std::runtime_error("failed to share all weight sources");
    w::Walker walker(p,[&](std::uint64_t id)->w::Controllers {
        if (auto v=active.find(id);v!=active.end())
            return {v->second->highMotion.get(),v->second->houseMotion.get()};
        return {};
    },props);
    auto previous=walker.feet();
    double maxXY{},maxRise{};
    std::size_t ticks{};
    const auto step=[&]{
        const auto pos=walker.feet();
        maxXY=std::max(maxXY,std::hypot(previous.x-pos.x,previous.y-pos.y));
        maxRise=std::max(maxRise,std::abs(previous.z-pos.z));
        previous=pos;
        state.update(pos.x,pos.y,walker.owner(),make,drop);
        ++ticks;
    };
    if(!walker.tour("mixed",step) || !walker.owner() || !walker.inside() || walker.feet().z<6.)
        throw std::runtime_error("failed to visit cafe and then 3F");
    if(!walker.tour("house",step) || !walker.owner() || !walker.inside() || walker.feet().z>1.)
        throw std::runtime_error("failed to leave 3F and enter hillside home");
    std::size_t entered{};
    for(const auto &lot:p.parcels) {
        if(!walker.tourParcel(lot.id,{},step) || walker.owner()!=lot.id || !walker.inside())
            throw std::runtime_error("unreachable parcel entrance: "+std::to_string(lot.id));
        ++entered;
    }
    if(maxXY>.066 || maxRise>.215 || state.metrics().peak>5)
        throw std::runtime_error("unbounded move or resident set");
    std::cout<<"PASS walkable real_scene_reload_pairs=20 parcels="<<p.parcels.size()
             <<" byte_identical=1 weak_scene_references_expired=1"
             <<" networks="<<models.metrics().models<<" scratch_bytes="<<models.metrics().scratchBytes
             <<" reachable_entrances="<<entered<<" peak_active="<<state.metrics().peak<<" ticks="<<ticks<<" max_xy="<<maxXY<<" max_rise="<<maxRise<<"\n";
} catch(const std::exception &e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
