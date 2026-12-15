#include "builder.hpp"
#include "engine/highrise/commercial.hpp"
#include "engine/hillside/model/layout_scorer.hpp"
#include <numbers>
#include <utility>

namespace omg::highrise::build {
namespace {
namespace c = commercial;
using enum c::Category;
constexpr double cabinetWidth=1.15, cabinetDepth=.45;

// One neural slot, many real objects. All offsets are local XY in metres;
// the same final transforms feed SAT, the walking controller and Vulkan.
struct Kit {
    Scene &s;
    int level;
    std::uint32_t room;
    double x, y;
    int facing;
    void put(const char *asset, double u, double v, double w, double d, double h,
             int turn=0, double base=0.) {
        auto a=u,b=v;
        if(facing==1) { a=-v; b=u; }
        if(facing==2) { a=-u; b=-v; }
        if(facing==3) { a=v; b=-u; }
        s.props.push_back({{{x+a,y+b,altitude(level)+base+.5*h},{.5*w,.5*d,.5*h},
                           ((turn+facing)%4)*(std::numbers::pi*.5),asset,true,false},
                           asset,level,room});
    }
    void expand(c::Category category) {
        switch(category) {
        case WORKSTATION_4X:
            for(double k:{-1.,1.}) for(double m:{-1.,1.}) {
                put("office_desk",m*.70,k*.38,1.4,.72,.74,k<0?2:0);
                put("office_chair",m*.70,k*1.08,.58,.58,1.,k<0?0:2);
                put("monitor",m*.70,k*.235,.52,.19,.41,k<0?2:0,.74);
            }
            put("divider",0,0,2.8,.04,.47,0,.74);
            break;
        case MEETING_TABLE_6X:
            put("meeting_table",0,0,3.,1.1,.76);
            for(double k:{-1.,1.}) for(double u:{-1.,0.,1.})
                put("office_chair",u,k*.92,.58,.58,1.,k<0?0:2);
            break;
        case RECEPTION_DESK:
            put("reception",0,.39,3.4,1.,1.12);
            for(double k:{-1.,1.}) put("office_chair",k*.79,-.52,.58,.58,1.);
            break;
        case PANTRY_COUNTER:
            put("pantry",0,0,3.,.60,.92);
            put("coffee_machine",.92,0,.38,.4,.4,0,.92);
            break;
        case CAFE_TABLE:
            put("dining_table",0,0,1.35,.78,.76);
            for(double k:{-1.,1.}) for(double m:{-1.,1.})
                put("dining_chair",m*.355,k*.75,.45,.49,.87,k<0?0:2);
            break;
        case LOUNGE_SOFA: put("sofa",0,0,2.18,.90,.84); break;
        case PLANTER: put("plant",0,0,.36,.36,1.08); break;
        case STORAGE_CABINET: put("bookcase",0,0,cabinetWidth,cabinetDepth,1.82); break;
        }
    }
};

// Project the unordered set into bounded placement regions. Each region has
// disjoint clearance and a functional role. Match network tokens once, using
// distance to the region and category/existence, never a fixed slot number.
struct Fit {
    Builder &owner;
    std::uint32_t room;
    double x,y,sign;
    std::array<c::Proposal,c::slots> predictions;
    std::array<bool,c::slots> taken{};
    dit::LayoutScorer *scorer{};
    Fit(Builder &b, std::uint32_t id, double cx, double cy, double inward)
        : owner(b),room(id),x(cx),y(cy),sign(inward) {}
    void sample(c::Room role, std::uint64_t seed) {
        std::array<float,c::slots*c::features> output{};
        struct Context { Fit &fit; c::Room role; } ctx{*this,role};
        owner.commercial.sample(c::condition(role,11.,9.1,0.,-sign,0.,sign),seed,output,
            {&ctx, [](void *ptr, std::span<const float> raw) {
                auto &context=*static_cast<Context *>(ptr);
                auto trial=context.fit;
                dit::LayoutScorer metrics;
                trial.scorer=&metrics;
                trial.predictions=c::decode(raw);
                trial.dress(context.role);
                return metrics.score();
            }});
        predictions=c::decode(output);
        ++owner.s.callsCommercial;
    }
    void put(c::Category category,Rect region,int direction, bool optional=false) {
        double best=1e30;
        std::size_t slot=c::slots;
        for(std::size_t i=0;i<c::slots;++i) {
            const auto &p=predictions[i];
            if(taken[i] || (optional && (p.category!=category || p.exists<=0))) continue;
            const double u=5.5*p.x,v=sign*4.55*p.y;
            const auto a=std::clamp(u,region.x0,region.x1)-u;
            const auto b=std::clamp(v,region.y0,region.y1)-v;
            const auto cost=(a*a+b*b)+(p.category==category?0.:180.)-(p.exists>0?120.:0.)-.1*p.exists;
            if(cost<best) { best=cost; slot=i; }
        }
        if(slot==c::slots) return;
        taken[slot]=true;
        const auto &p=predictions[slot];
        const double px=x+std::clamp(5.5*p.x,region.x0,region.x1);
        const double py=y+sign*std::clamp(sign*4.55*p.y,region.y0,region.y1);
        if(direction<0) direction=p.fy<0?2:0;
        if (scorer) {
            const std::array<double,4> fx{0,-1,0,1}, fy{1,0,-1,0};
            const double u=px-x, v=py-y;
            scorer->placement(u-5.5*p.x,v-4.55*p.y,p.category==category && p.exists>0,
                              fx[direction]*p.fx+fy[direction]*p.fy);
            if (category==STORAGE_CABINET || category==PANTRY_COUNTER)
                scorer->clearance += 1.;
            // Protect the centre approach and push taller clusters away from exterior glazing.
            scorer->circulation += std::min(1.,std::max(std::abs(u),std::abs(v+sign*4.))*.45);
        } else
            Kit{owner.s,owner.level,room,px,py,direction}.expand(category);
    }
    // Fit along the core-side wall. A legal interval must cover the entire
    // back of the cabinet, excluding door openings and every glazed segment.
    void wallCabinet(double at) {
        const double intoRoom=x<0?-1.:1.;
        const double edge=x-intoRoom*5.5;
        const double cy=y+sign*at;
        constexpr double slide=.12, margin=.025;
        const auto solid=std::ranges::find_if(owner.s.walls,[&](const WallSegment &w) {
            return w.level==owner.level && !w.axisX && !w.no_tall_wall_furniture &&
                w.kind==WallKind::SolidInterior && std::abs(edge-(w.plane+intoRoom*w.thickness*.5))<eps &&
                w.lo<=cy-cabinetWidth*.5-slide && w.hi>=cy+cabinetWidth*.5+slide;
        });
        if(solid==owner.s.walls.end()) return;
        const double px=edge+intoRoom*(cabinetDepth*.5+margin)-x;
        put(STORAGE_CABINET,{px,at-slide,px,at+slide},x<0?1:3);
    }
    void dress(c::Room role) {
        const int towardDoor=sign>0?2:0;
        switch(role) {
        case c::Room::Lobby: {
            const auto first=std::ranges::find(predictions,RECEPTION_DESK,&c::Proposal::category);
            const int k=first!=predictions.end() && first->x<0 ? -1:1;
            put(RECEPTION_DESK,{k*3.48-.19,1.36,k*3.48+.19,2.67},towardDoor);
            for(double v:{0.,2.57})
                put(LOUNGE_SOFA,{-k*4.68-.21,v-.15,-k*4.68+.21,v+.15},k>0?3:1);
            put(PLANTER,{-k*4.77-.26,-2.3,-k*4.77+.26,-1.65},0);
            put(PLANTER,{k*4.7-.25,-4.2,k*4.7+.25,-3.4},0,true);
            return;
        }
        case c::Room::OfficeOpen:
            for(double u:{-2.94,2.94}) for(double v:{-2.10,2.10})
                put(WORKSTATION_4X,{u-.32,v-.22,u+.32,v+.22},-1);
            wallCabinet(0.);
            break;
        case c::Room::MeetingRoom:
            put(MEETING_TABLE_6X,{-.40,-.25,.40,.48},-1);
            for(double v:{-.82,.82}) wallCabinet(v);
            break;
        case c::Room::Pantry:
            put(PANTRY_COUNTER,{-.16,4.00,.16,4.18},towardDoor);
            for(double u:{-2.75,2.75}) put(CAFE_TABLE,{u-.37,-.82,u+.37,.42},-1);
            wallCabinet(2.1);
            break;
        case c::Room::Cafe:
        case c::Room::ConvenienceStore:
            throw std::invalid_argument("retail conditions require a shop layout");
        }
        for(double u:{-5.08,5.08}) for(double v:{-4.,4.})
            put(PLANTER,{u-.13,v-.22,u+.13,v+.22},0,true);
    }
};
} // namespace

void Builder::office(Unit &u) {
    // A full-floor tenant mix, with two open workrooms, shared meeting suite
    // and pantry, all opening independently onto the same lit circulation spine.
    const int number=u.id%4;
    const auto role=number==1?Meeting:number==3?Pantry:OfficeOpen;
    const auto type=role==Meeting?c::Room::MeetingRoom:role==Pantry?c::Room::Pantry:c::Room::OfficeOpen;
    const double cx=u.center.x,cy=u.center.y,n=cy>0?1.:-1.;
    auto id=room(role,cx,cy,11.,9.1);
    u.rooms.push_back(static_cast<std::uint32_t>(id));
    s.portals.push_back({{cx,1.5*n,z},{0,n,0},1.21,2.26,Kind::Office,level,u.id,hall,id});
    partition(true,1.5*n,cx<0?-15.4:4.2,cx<0?-4.2:15.4,.20,
              static_cast<int>(u.portal),role==Meeting || role==OfficeOpen);
    const double side=cx<0?-4.3:4.3, lo=n<0?-10.7:1.6, hi=n<0?-1.6:10.7;
    if(role==Meeting) {
        // Mostly glass; only a short solid backing at the core for storage.
        partition(false,side,lo,cy-1.6,.2,-1,true);
        partition(false,side,cy-1.6,cy+1.6,.2,-1);
        partition(false,side,cy+1.6,hi,.2,-1,true);
    } else partition(false,side,lo,hi,.2,-1);
    for(double i:{-3.,0.,3.}) for(double j:{-2.1,2.1})
        lamp(cx+i,cy+j,1.80,.28);
    Fit fit(*this,u.rooms.front(),cx,cy,n);
    fit.sample(type,u.seed);
    fit.dress(type);
}

void Builder::lobby() {
    Fit fit(*this,static_cast<std::uint32_t>(hall),0,-6.35,1.);
    fit.sample(c::Room::Lobby,derive(s.seed,0,0));
    fit.dress(c::Room::Lobby);
    for(double x:{-12.,-8.,-4.,0.,4.,8.,12.}) for(double y:{-8.55,-4.15,7.6})
        lamp(x,y,1.64,.24);
    for(double k:{-1.,1.}) {
        // Transfer columns pick up the standard floor perimeter. The wing
        // facing the street is a waiting area, not an empty plinth.
        for(double v:{-8.1,-2.4,2.4,8.1}) {
            const double x=k*7.5;
            add("stone",{x-.29,v-.29,x+.29,v+.29},z,top);
            add("feature",{x-.29,v-.313,x+.29,v-.29},z+.16,top-.16);
        }
        for(double v:{-5.1,5.1}) {
            for(double d:{-1.,1.}) {
                const auto yaw=d<0?0:2;
                Kit{s,0,static_cast<std::uint32_t>(hall),k*11.2,v+d*1.66,yaw}.expand(c::LOUNGE_SOFA);
            }
            Kit{s,0,static_cast<std::uint32_t>(hall),k*11.2,v,0}.put("coffee_table",0,0,1.06,.56,.42);
            Kit{s,0,static_cast<std::uint32_t>(hall),k*13.5,v+.25,0}.expand(c::PLANTER);
        }
    }
}
} // namespace omg::highrise::build
