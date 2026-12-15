#include "game/settlement/walkable_walk.hpp"
#include "engine/persistence/world_save.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace omg::settlement::walkable {
namespace {
using B=hillside::Point;
constexpr double radius=.26, dt=1./60.;
Point rotate(Point p,double yaw) {
    const auto c=std::cos(yaw),s=std::sin(yaw);
    return {c*p.x-s*p.y,s*p.x+c*p.y,p.z};
}
Point world(const Parcel& lot,B q) {
    auto p=rotate({q.x,q.y,q.z},lot.yaw);
    return {p.x+lot.origin.x,p.y+lot.origin.y,p.z+lot.origin.z};
}
B local(const Parcel& lot,Point p) {
    auto q=rotate({p.x-lot.origin.x,p.y-lot.origin.y,p.z-lot.origin.z},-lot.yaw);
    return {q.x,q.y,q.z};
}
double length(Point p,Point q) {return std::hypot(p.x-q.x,p.y-q.y);}
bool contains(const Rect& r,Point p,double pad=0.) {
    return p.x>=r.x0-pad && p.x<=r.x1+pad && p.y>=r.y0-pad && p.y<=r.y1+pad;
}
B anchor(Controllers c) {return c.high?c.high->streetAnchor():c.house->streetAnchor();}
bool exists(Controllers c) {return c.high||c.house;}
}
Walker::Walker(const Plan& p,Lookup lookup,std::span<const StreetProp> street)
    :plan_(p),lookup_(std::move(lookup)),street_(street),outdoors_(p.spawn) {}
std::optional<std::uint64_t> Walker::owner() const {return parcel_?std::optional{parcel_->id}:std::nullopt;}
Point Walker::feet() const {
    if(!parcel_) return outdoors_;
    const auto c=lookup_(parcel_->id);
    return world(*parcel_,c.high?c.high->feet():c.house->feet());
}
Point Walker::eye() const {
    if(!parcel_) return {outdoors_.x,outdoors_.y,outdoors_.z+1.6};
    const auto c=lookup_(parcel_->id);
    return world(*parcel_,c.high?c.high->eye():c.house->eye());
}
Point Walker::facing() const {
    if(!parcel_) return {std::cos(yaw_)*std::cos(pitch_),std::sin(yaw_)*std::cos(pitch_),std::sin(pitch_)};
    const auto c=lookup_(parcel_->id);
    const auto f=c.high?c.high->facing():c.house->facing();
    return rotate({f.x,f.y,f.z},parcel_->yaw);
}
bool Walker::inside() const {
    if(!parcel_ || !contains(parcel_->footprint,feet())) return false;
    const auto c=lookup_(parcel_->id);
    const auto f=local(*parcel_,feet());
    const auto a=anchor(c);
    return f.y>=a.y+(c.house?3.26:2.01);
}
bool Walker::peeking() const {
    if(!parcel_) return false;
    const auto c=lookup_(parcel_->id);
    return c.high?c.high->peeking():c.house->peeking();
}
void Walker::capture(planet::DistrictState& out) const {
    const auto p=feet(),f=facing();
    out.feet={p.x,p.y,p.z};
    out.facing={f.x,f.y,f.z};
    out.building=owner();
    if(parcel_) {
        const auto c=lookup_(parcel_->id);
        out.floor=unsigned(c.high?c.high->floor():c.house->floor());
        out.doors=c.high?c.high->saveDoors():c.house->saveDoors();
    } else {
        out.floor=0;
        out.doors.clear();
    }
}
void Walker::restore(const planet::DistrictState& in) {
    const Point p{in.feet.x,in.feet.y,in.feet.z},f{in.facing.x,in.facing.y,in.facing.z};
    if(std::abs(f.z)>std::sin(1.4)+1.e-12 || !in.windows.empty() || !in.rooms.empty() || in.deadbolt!=0.)
        throw std::invalid_argument("invalid saved street controller state");
    if(!in.building) {
        if(propBlocks(p) || lotBlocks(p))
            throw std::invalid_argument("saved outdoor pose is obstructed");
        // The stepper slews the feet over curbs and ramps. Preserve that exact
        // in-flight height instead of snapping back to the support surface.
        if(height_) {
            const auto ground=height_(p.x,p.y);
            if(!ground || std::abs(*ground-p.z)>.27)
                throw std::invalid_argument("saved outdoor pose lacks support");
        }
        outdoors_=p;
        yaw_=std::atan2(f.y,f.x);
        pitch_=std::asin(f.z);
        parcel_=nullptr;
    } else {
        const auto it=std::ranges::find(plan_.parcels,*in.building,&Parcel::id);
        if(it==plan_.parcels.end() || !contains(it->footprint,p,4.25))
            throw std::invalid_argument("saved walker outside active parcel");
        const auto c=lookup_(it->id);
        if(!exists(c)) throw std::logic_error("restore requires the active parcel payload");
        const auto direction=rotate(f,-it->yaw);
        const auto adopt=[&](auto& motion) {
            motion.restoreDoors(in.doors);
            if(!motion.adopt(local(*it,p),{direction.x,direction.y,direction.z}) ||
               unsigned(motion.floor())!=in.floor)
                throw std::invalid_argument("invalid saved building pose or floor");
        };
        if(c.high) adopt(*c.high); else adopt(*c.house);
        parcel_=&*it;
    }
    events_.clear();
    returnPath_.clear();
}
double Walker::opening() const {
    if(!parcel_) throw std::logic_error("street walker has no active building");
    const auto c=lookup_(parcel_->id);
    return c.high?c.high->opening():c.house->opening();
}
void Walker::collect(std::span<const city::home::DoorEvent> events) {
    for(auto event:events) {
        const auto q=event.location;
        const auto p=world(*parcel_,{q.x,q.y,q.z});
        event.location={p.x,p.y,p.z};
        event.id|=parcel_->id<<32;
        events_.push_back(event);
    }
}
void Walker::outdoorGeometry(Support height,Obstacle obstacle) {
    height_=std::move(height);
    obstacle_=std::move(obstacle);
    if(!parcel_) outdoors_.z=height_(outdoors_.x,outdoors_.y).value();
}
bool Walker::streetClear(Point p) const {
    return !propBlocks(p) && std::ranges::none_of(plan_.parcels,[&](const auto& lot){
        return contains(lot.footprint,p,radius);
    });
}
bool Walker::adoptOutside(Point p,double yaw) {
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||!std::isfinite(yaw))
        throw std::invalid_argument("invalid outdoor pose");
    if(height_) {
        const auto ground=height_(p.x,p.y);
        if(!ground) return false;
        p.z=*ground;
    }
    if(!streetClear(p)) return false;
    // A successful external arrival releases any previous room controller.
    parcel_=nullptr;
    returnPath_.clear();
    outdoors_=p;
    yaw_=std::remainder(yaw,2*std::numbers::pi);
    pitch_=0.;
    return true;
}
void Walker::observe() {if(observer_) observer_();}
void Walker::lookAt(Point p) {
    if(parcel_) {
        auto c=lookup_(parcel_->id); auto q=local(*parcel_,p);
        if(c.high) c.high->lookAt(q); else c.house->lookAt(q);
        return;
    }
    const auto e=eye();
    yaw_=std::atan2(p.y-e.y,p.x-e.x);
    pitch_=std::clamp(std::atan2(p.z-e.z,length(p,e)),-1.4,1.4);
}
bool Walker::propBlocks(Point target) const {
    constexpr double playerHeight=1.78;
    if(obstacle_&&obstacle_(target)) return true;
    for(const auto &prop:street_) {
        if(target.z+playerHeight<=prop.center.z-prop.half.z ||
           target.z>=prop.center.z+prop.half.z ||
           std::abs(target.x-prop.center.x)>radius+prop.half.x ||
           std::abs(target.y-prop.center.y)>radius+prop.half.y) continue;
        for(const auto &part:prop.parts) {
            if(target.z+playerHeight<=part.center.z-part.half.z ||
               target.z>=part.center.z+part.half.z) continue;
            const auto dx=std::max(0.,std::abs(target.x-part.center.x)-part.half.x);
            const auto dy=std::max(0.,std::abs(target.y-part.center.y)-part.half.y);
            if(dx*dx+dy*dy<radius*radius) return true;
        }
    }
    return false;
}
bool Walker::lotBlocks(Point target) const {
    return std::ranges::any_of(plan_.parcels,[&](const auto& p) {
        if(!contains(p.footprint,target,radius)) return false;
        const auto c=lookup_(p.id);
        // A house may reserve a landscaping footprint larger than the house.
        // Permit the front apron, but still block the wall itself.
        return !c.house || local(p,target).y>=anchor(c).y+3.25-radius;
    });
}
bool Walker::outsideStep(Point target,double delta) {
    if(propBlocks(target)) return false;
    // Do not permit an inactive building to be crossed while its interiors
    // are pending. Adoption is a capsule/support query at the current pose,
    // not a teleport to the controller's original spawn.
    for(const auto& lot:plan_.parcels) {
        const auto c=lookup_(lot.id);
        if(!exists(c)) continue;
        auto q=local(lot,target);
        const auto a=anchor(c);
        // A generously wide front apron also admits both retail entrances of
        // the shared podium; the building controller remains sole wall solver.
        if(!contains(lot.footprint,target,4.) || q.y<a.y-.30 ||
            q.y>a.y+(c.house?3.10:1.85)) continue;
        const auto wanted=c.high?c.high->streetSurface(q):c.house->streetSurface(q);
        if(!std::isfinite(wanted)) continue;
        auto at=local(lot,outdoors_);
        const auto align=std::clamp(wanted-at.z,-delta*1.8,delta*1.8);
        target.z=outdoors_.z+align;
        const auto here=c.high?c.high->streetSurface(at):c.house->streetSurface(at);
        if(std::isfinite(here) && std::abs(here-at.z)<=delta*1.8) {
            at.z=here;
            const auto f=local(lot,{lot.origin.x+facing().x,lot.origin.y+facing().y,lot.origin.z+facing().z});
            if(c.high?c.high->adopt(at,f):c.house->adopt(at,f)) {parcel_=&lot;return true;}
        }
        break;
    }
    if(lotBlocks(target)) return false;
    outdoors_=target;
    return false;
}
void Walker::step(city::home::Intent in,double delta) {
    if(!(delta>0. && delta<=.1) || !std::isfinite(in.turn) || !std::isfinite(in.tilt) ||
        !std::isfinite(in.move.x)||!std::isfinite(in.move.y)) throw std::invalid_argument("invalid street motion");
    events_.clear();
    if(!parcel_) {
        yaw_=std::remainder(yaw_+in.turn,2*std::numbers::pi);
        pitch_=std::clamp(pitch_+in.tilt,-1.4,1.4);
        in.turn=in.tilt=0.;
        const auto shift=rotate({in.move.y,-in.move.x,0},yaw_);
        const double speed=(in.run?3.85:1.82)*delta/std::max(1.,std::hypot(shift.x,shift.y));
        auto p=outdoors_;
        p.x+=shift.x*speed;p.y+=shift.y*speed;
        const auto support=height_?height_(p.x,p.y):0.;
        if(support && (!height_ || std::abs(*support-p.z)<.27)) {
            p.z+=std::clamp(*support-p.z,-delta*1.8,delta*1.8);
            outsideStep(p,delta);
        }
    }
    if(parcel_) {
        const auto c=lookup_(parcel_->id);
        const auto current=feet(), movementFacing=facing();
        const auto ahead=rotate({in.move.y,-in.move.x,0},std::atan2(movementFacing.y,movementFacing.x)+in.turn);
        const auto speed=(in.run?3.85:1.82)*delta/std::max(1.,std::hypot(ahead.x,ahead.y));
        if(propBlocks({current.x+speed*ahead.x,current.y+speed*ahead.y,current.z})) in.move={};
        if(c.high) c.high->step(in,delta); else c.house->step(in,delta);
        collect(c.high?c.high->events():c.house->events());
        const auto p=feet();
        const auto q=local(*parcel_,p);
        const auto a=anchor(c);
        if(q.z<=a.z+.30 && (q.y<a.y-.62 || !contains(parcel_->footprint,p,4.25))) {
            const auto f=facing();
            outdoors_=p;
            yaw_=std::atan2(f.y,f.x);pitch_=std::asin(std::clamp(f.z,-1.,1.));
            parcel_=nullptr;
        }
    }
    observe();
}
bool Walker::moveTo(Point target) {
    for(int i=0;i<6500;++i) {
        const auto p=feet();
        const auto d=length(target,p);
        if(d<.008) return true;
        const auto f=facing();
        city::home::Intent intent;
        intent.turn=std::atan2(target.y-p.y,target.x-p.x)-std::atan2(f.y,f.x);
        intent.tilt=-std::asin(std::clamp(f.z,-1.,1.));
        intent.move.y=std::min(d/(1.82*dt),1.);
        step(intent,dt);
        if(i>8 && length(feet(),p)<1e-7) return false;
    }
    return false;
}
bool Walker::leave() {
    for(auto i=returnPath_.rbegin();i!=returnPath_.rend();++i)
        if(!moveTo(*i)) return false;
    returnPath_.clear();
    if(!parcel_) return true;
    const auto a=anchor(lookup_(parcel_->id));
    return moveTo(world(*parcel_,{a.x,a.y-.95,a.z})) && !parcel_;
}
bool Walker::go(const Parcel& lot) {
    const auto& road=plan_.roads.front();
    if(parcel_ && !leave()) return false;
    const auto p=feet();
    const auto onNorth=p.y>=road.a.y, goalNorth=lot.approach.y>=road.a.y;
    const double sy=(onNorth?1.:-1.)*(road.halfWidth+road.sidewalkWidth*.5);
    if(!moveTo({p.x,road.a.y+sy,0})) return false;
    // Cross at the actual protected zebra instead of cutting through the
    // curb strip beside a bench or planter at the destination's X.
    if(onNorth!=goalNorth) {
        constexpr double crossing=-3.72;
        if(!moveTo({crossing,road.a.y+sy,0}) ||
           !moveTo({crossing,road.a.y-sy,0})) return false;
    }
    const double routeY=road.a.y+(onNorth==goalNorth?sy:-sy);
    if(!moveTo({lot.approach.x,routeY,0}) || !moveTo(lot.approach)) return false;
    const auto c=lookup_(lot.id);
    if(!exists(c)) return false;
    return moveTo(world(lot,anchor(c))) && owner()==lot.id;
}
bool Walker::visit(const Parcel& lot,std::string_view view) {
    if(!go(lot)) return false;
    const auto c=lookup_(lot.id);
    returnPath_={feet()};
    const auto record=[&](const auto& motion) {
        events_.clear();
        collect(motion.events());
        const auto p=feet();
        // Keep every horizontal step so reversing a stair traverse follows
        // the same landings, without cutting across a rail or sloped tread.
        if(length(returnPath_.back(),p)>1e-6) returnPath_.push_back(p);
        observe();
    };
    if(view.empty()) {
        switch(lot.kind) {
        case Kind::HillsideHouse: view="living";break;
        case Kind::MixedUse: view="apartment3";break;
        case Kind::HighRise: view="frontage";break;
        case Kind::Cafe: case Kind::Store: view="interior";break;
        }
    }
    return c.high?c.high->travel(view,record):c.house->travel(view,record);
}

bool Walker::leaveBuilding(const StepObserver& step) {
    observer_=step;
    struct Reset {StepObserver& f;~Reset(){f={};}} guard{observer_};
    return leave();
}

bool Walker::tourParcel(std::uint64_t id,std::string_view view,const StepObserver& afterStep) {
    const auto it=std::ranges::find(plan_.parcels,id,&Parcel::id);
    if(it==plan_.parcels.end()) return false;
    observer_=afterStep;
    struct Reset {StepObserver& f;~Reset(){f={};}} guard{observer_};
    return visit(*it,view);
}

bool Walker::tour(std::string_view destination,const StepObserver& afterStep) {
    if(destination=="street") return true;
    observer_=afterStep;
    struct Reset {StepObserver& f;~Reset(){f={};}} guard{observer_};
    const auto byKind=[&](Kind kind,std::string_view view) {
        const auto it=std::ranges::find(plan_.parcels,kind,&Parcel::kind);
        return it!=plan_.parcels.end() && visit(*it,view);
    };
    if(destination=="cafe" || destination=="shop") return byKind(Kind::Cafe,"interior");
    if(destination=="store") return byKind(Kind::Store,"interior");
    if(destination=="mixed" || destination=="cross") {
        if(!byKind(Kind::Cafe,"interior")) return false;
        if(!byKind(Kind::MixedUse,"apartment3")) return false;
        return destination=="mixed" || byKind(Kind::HillsideHouse,"living");
    }
    if(destination=="house") return byKind(Kind::HillsideHouse,"living");
    return false;
}
}
