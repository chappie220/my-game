#include "walkable_props.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace omg::settlement::walkable {
namespace {
constexpr double roadMargin=.19;
std::uint64_t hash(std::uint64_t v) {
    v=(v^(v>>30))*0xbf58476d1ce4e5b9ULL;
    v=(v^(v>>27))*0x94d049bb133111ebULL;
    return v^(v>>31);
}
bool overlaps(double a,double b,double c,double d) { return a<d && c<b; }
Rect box(const StreetProp &p) {
    return {p.center.x-p.half.x,p.center.y-p.half.y,p.center.x+p.half.x,p.center.y+p.half.y};
}
bool intersects(Rect a,Rect b) {
    return overlaps(a.x0,a.x1,b.x0,b.x1) && overlaps(a.y0,a.y1,b.y0,b.y1);
}
double houseDoor(std::uint64_t seed) {
    return (seed%2?1.:-1.)*(seed%7==0?3.45:.9+.08*double((seed*7)%10));
}
bool reserved(const Plan &p,Rect a,double side) {
    for(const auto &lot:p.parcels) {
        if(intersects(a,lot.footprint)) return true;
        if(lot.kind==Kind::HillsideHouse) {
            // The complete sight corridor crosses both curb strips; reserve
            // its interval even when placing on the *other* side of the road.
            const auto residentSide=std::copysign(1.,lot.origin.y);
            for(const auto &other:p.parcels) {
                if(other.kind!=Kind::MixedUse || other.origin.y*residentSide>=0) continue;
                const double from=lot.origin.y-residentSide*4.65,to=other.origin.y+residentSide*11.;
                const double u=(a.y0-from)/(to-from),v=(a.y1-from)/(to-from);
                if(std::max(u,v)<0. || std::min(u,v)>1.) continue;
                for(double t:{std::clamp(u,0.,1.),std::clamp(v,0.,1.)}) {
                    const auto x=std::lerp(lot.origin.x,other.origin.x-residentSide*9.5,t);
                    const auto width=std::lerp(4.6,5.0,t);
                    if(overlaps(a.x0,a.x1,x-width,x+width)) return true;
                }
            }
        }
        if(lot.origin.y*side<0) continue;
        const auto protect=[&](double offset,double half) {
            const auto x=lot.origin.x+side*offset;
            return overlaps(a.x0,a.x1,x-half,x+half);
        };
        switch(lot.kind) {
        case Kind::Cafe: case Kind::Store:
            // Keep the shop approach and the path from spawn to the parked car clear.
            if(protect(-.60,1.65) || protect(0,1.3)) return true;
            if(overlaps(a.x0,a.x1,parkingBays.front().x-.5,p.spawn.x+.5)) return true;
            break;
        case Kind::MixedUse:
            // Cafe, residential lobby and market, in the facade's local X.
            if(protect(-10.70,1.6) || protect(0,2.1) || protect(9.50,1.6)) return true;
            break;
        case Kind::HighRise:
            if(protect(0,5.4)) return true;
            break;
        case Kind::HillsideHouse:
            if(protect(houseDoor(lot.seed),2.2)) return true;
            break;
        }
    }
    return false;
}
StreetProp make(PropMesh mesh,double x,double y,std::uint64_t variation) {
    const Point half=mesh==PropMesh::Tree ? Point{.21,.21,1.175} : Point{.19,.19,lampHeight*.5};
    return {{x,y,sidewalkZ+half.z},half,mesh,variation};
}
} // namespace

Rect streetFootprint(const StreetProp &o) {
    if(o.mesh!=PropMesh::Tree) return box(o);
    return {o.center.x-pitHalfLength,o.center.y-o.pitWidth,
            o.center.x+pitHalfLength,o.center.y+o.pitWidth};
}

namespace {
Rect overhead(const StreetProp &o) {
    const double x=o.center.x,y=o.center.y;
    if(o.mesh==PropMesh::Tree) {
        const auto form=treeForm(o.variation);
        const double r=std::max(form.radiusX,form.radiusY);
        return {x-r,y-r,x+r,y+r};
    }
    if(o.mesh!=PropMesh::Lamp) return box(o);
    const double end=y-std::copysign(armReach+.8,y);
    return {x-.22,std::min(y,end)-.1,x+.22,std::max(y,end)+.1};
}
bool belongs(const Plan &p,const StreetProp &o,double walk=pedestrianLane) {
    const auto a=streetFootprint(o);
    const auto side=std::copysign(1.,o.center.y);
    const auto yNear=std::min(std::abs(a.y0),std::abs(a.y1));
    const auto yFar=std::max(std::abs(a.y0),std::abs(a.y1));
    const auto crown=overhead(o);
    for(const auto &bay:parkingBays)
        if(side*bay.y>0 && overlaps(crown.x0,crown.x1,bay.x-bayHalfLength,bay.x+bayHalfLength))
            return false;
    // Keep both dropped landings and the approaches through the stop lines clear.
    if(reserved(p,a,side) || overlaps(crown.x0,crown.x1,stopWest,stopEast)) return false;
    for(const auto &lot:p.parcels) {
        if(intersects(crown,lot.footprint)) return false;
        if(lot.kind==Kind::HighRise && side*lot.origin.y>0 &&
           overlaps(crown.x0,crown.x1,lot.origin.x-5.4,lot.origin.x+5.4)) return false;
    }
    return std::ranges::any_of(p.roads,[&](const Road &r) {
        return a.x0>=r.a.x+.2 && a.x1<=r.b.x-.2 &&
            yNear>=r.halfWidth+roadMargin && yFar<=r.halfWidth+r.sidewalkWidth-walk;
    });
}
bool conflict(const StreetProp &a,const StreetProp &b) {
    return a.center.y*b.center.y>0 && std::abs(a.center.x-b.center.x)<6.;
}
}

TreeForm treeForm(std::uint64_t variation) {
    const auto unit=[&](unsigned shift){return double((variation>>shift)&0xffffu)/65535.;};
    return {6.12+.96*unit(0),1.99+.35*unit(16),1.85+.45*unit(32),
            2.*std::numbers::pi*unit(48)};
}

std::vector<StreetProp> furnishFrontage(const Plan &plan,std::uint64_t seed,const Footing &support) {
    using enum PropMesh;
    std::vector<StreetProp> out;
    auto attempt=[&](PropMesh mesh,Point half,double x,double side) {
        const auto &road=x<plan.roads.front().b.x ? plan.roads.front() : plan.roads.back();
        const auto key=hash(seed ^ (std::uint64_t(std::llround((x+128.)*1000.))<<4)
                                ^ (std::uint64_t(mesh)<<1) ^ std::uint64_t(side>0));
        const auto y=side*(road.halfWidth+.515+.028*(double(key&255u)/255.-.5));
        StreetProp item{{x,y,0},half,mesh,key,{},pocketHalfWidth};
        const auto base=streetFootprint(item);
        const auto crown=overhead(item);
        if(!belongs(plan,item,planetWalkLane)) return false;
        const auto pad=[](Rect a,double d){return Rect{a.x0-d,a.y0-d,a.x1+d,a.y1+d};};
        // The *whole* projecting fascia, including awnings and signs, is
        // reserved for pedestrians and indoor transitions.
        for(const auto &lot:plan.parcels)
            if(intersects(pad(crown,.68),lot.footprint)) return false;
        for(const auto &other:out) {
            if(other.center.y*side<0.) continue;
            if(intersects(pad(base,.32),streetFootprint(other))) return false;
            if((mesh==Tree || mesh==Lamp) && (other.mesh==Tree || other.mesh==Lamp)) {
                if(intersects(pad(crown,.45),overhead(other))) return false;
                if(mesh==other.mesh && std::abs(other.center.x-x)<(mesh==Tree?5.1:11.)) return false;
            }
        }
        const auto seat=support(base,crown);
        if(!seat) return false;
        item.seat=*seat;
        item.center.z=seat->height+half.z;
        out.push_back(item);
        return true;
    };
    auto seek=[&](PropMesh mesh,Point half,double station,double side,int steps) {
        for(int i=0;i<=steps;++i) {
            const double offset=((i+1)/2)*(i%2?.42:-.42);
            if(attempt(mesh,half,station+offset,side)) return true;
        }
        return false;
    };
    const auto &road=plan.roads.front();
    const auto end=plan.roads.back().b.x;
    for(double side:{-1.,1.}) {
        // Crosswalk protection and one utility box on the departure side.
        for(const double x:{stopWest-.57,stopEast+.57})
            seek(Bollard,{.115,.115,.405},x,side,6);
        if(!seek(Cabinet,{.448,.201,.60},side>0?stopWest-2.:stopEast+2.,side,8))
            seek(Cabinet,{.448,.201,.60},plan.roads.front().b.x+side*5.35,side,10);
        // Frontage furniture follows shop positions, sorted by persistent
        // identity, so reordering the parcel stream cannot reorder decisions.
        std::vector<const Parcel*> fronts;
        for(const auto &lot:plan.parcels)
            if(side*lot.origin.y>0 && lot.kind!=Kind::HillsideHouse) fronts.push_back(&lot);
        std::ranges::sort(fronts,{},&Parcel::id);
        for(auto lot:fronts) {
            const double span=lot->kind==Kind::MixedUse?4.7:lot->kind==Kind::HighRise?8.:3.35;
            const auto sign=(hash(lot->id^seed)&1u)?1.:-1.;
            for(double dir:{sign,-sign}) {
                if(seek(Bench,{.908,.29,.46},lot->origin.x+span*dir,side,8)) {
                    const double x=out.back().center.x;
                    if(!attempt(Bins,{.436,.246,.501},x+dir*1.89,side))
                        attempt(Bins,{.436,.246,.501},x-dir*1.89,side);
                    break;
                }
            }
        }
        // A light near each service catchment, then infill tree pockets.
        // Use independent jitter streams on either side of the carriageway.
        auto run=[&](PropMesh kind,Point half,double gap,int reach) {
            auto key=hash(seed+std::uint64_t(side>0)+unsigned(kind)*2);
            for(double x=road.a.x+3.; x<end-1.; x+=gap) {
                key=hash(key+0x9e3779b97f4a7c15ULL);
                seek(kind,half,x+gap*(.56*double(key&65535u)/65535.-.07),side,reach);
            }
        };
        run(Lamp,{.19,.19,lampHeight*.5},15.8,24);
        run(Tree,{.23,.23,1.175},8.8,16);
        run(Planter,{.826,.295,.41},18.6,9);
    }
    return out;
}

std::vector<StreetProp> streetProps(const Plan &p,std::uint64_t seed,const StreetSupport &support) {
    std::vector<StreetProp> out;
    auto add=[&](const Road &r,double x,double side,PropMesh mesh,std::uint64_t variation) {
        auto o=make(mesh,x,side*(r.halfWidth+.60),variation);
        if(!belongs(p,o)) return false;
        if(support && !support(streetFootprint(o),overhead(o))) return false;
        out.push_back(std::move(o));
        return true;
    };
    const auto &arterial=p.roads.front();
    for(const auto &r:p.roads) for(double side:{-1.,1.}) {
        // Keep the end stations clear and separate the two fixture runs.
        const bool first=&r==&arterial;
        const double start=r.a.x+(first?2.:6.5);
        const double end=r.b.x-(first?5.5:2.);
        // Compare both phases on the arterial. A lamp can fit between
        // entrances where a crown cannot. Keep six metres between stations.
        const auto base=out.size();
        auto place=[&](bool tree) {
            for(double x=start;x<=end;) {
                const auto station=std::uint64_t((x-arterial.a.x)*2.);
                const auto key=hash(seed+2*station+std::uint64_t(side>0));
                if(add(r,x,side,tree?PropMesh::Tree:PropMesh::Lamp,key)) {
                    tree=!tree;
                    x+=6.;
                } else {
                    x+=.5;
                }
            }
        };
        place(true);
        if(first) {
            std::vector<StreetProp> treesFirst(out.begin()+base,out.end());
            out.resize(base);
            place(false);
            if(treesFirst.size()>=out.size()-base) {
                out.resize(base);
                out.insert(out.end(),treesFirst.begin(),treesFirst.end());
            }
        }
    }
    return out;
}
bool streetPropValid(const Plan &p,const std::vector<StreetProp>& props) {
    for(std::size_t i=0;i<props.size();++i) {
        const auto &o=props[i];
        if(!belongs(p,o) || std::abs(o.center.z-o.half.z-sidewalkZ)>1e-8) return false;
        for(std::size_t j=0;j<i;++j) if(conflict(o,props[j])) return false;
    }
    return true;
}
}
