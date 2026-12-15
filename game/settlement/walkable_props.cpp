#include "walkable_props.hpp"
#include <algorithm>
#include <cmath>

namespace omg::settlement::walkable {
namespace {
using M=PropMesh;
using F=PropMaterial;
constexpr double lane=1.5;
constexpr double roadMargin=.06;
enum class Type { Lamp, Tree, Seat, Bin, Bollard };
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
    // Crosswalk stripes span [-4.945,-2.575]; reserve both landings
    // plus an extra 1.6 m approach on either side of the crossings.
    if(overlaps(a.x0,a.x1,-6.55,-.97)) return true;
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
            // Protect the full bay, not just the sliding leaf.
            if(overlaps(a.x0,a.x1,lot.footprint.x0-.15,lot.footprint.x1+.15)) return true;
            break;
        case Kind::MixedUse:
            if(overlaps(a.x0,a.x1,lot.footprint.x0-.15,lot.footprint.x1+.15)) return true;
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
StreetProp make(Type type,double x,double y,double variation) {
    StreetProp o;
    auto add=[&](M mesh,F mat,double dx,double z,double w,double d,double h,double dy=0) {
        o.parts.push_back({{x+dx,y+dy,z},{w,d,h},mesh,mat});
    };
    switch(type) {
    case Type::Lamp:
        add(M::Post,F::Metal,0,.085,.14,.14,.085);
        add(M::Taper,F::Metal,0,1.67,.059,.059,1.60);
        add(M::Post,F::Metal,0,3.28,.20,.20,.065);
        add(M::Post,F::LampGlow,0,3.23,.165,.165,.027);
        break;
    case Type::Tree: {
        add(M::Post,F::Planter,0,.09,.43,.43,.09);
        add(M::Taper,F::Bark,0,1.40,.087,.087,1.29);
        const double height=2.35+.22*variation;
        add(M::Crown,F::Leaves,0,height,.39,.39,.48);
        add(M::Crown,F::Leaves,-.04,height+.36,.36,.36,.46);
        add(M::Crown,F::Leaves,.04,height+.67,.25,.25,.42);
        break;
    }
    case Type::Seat:
        for(double dx:{-.55,.55}) add(M::Box,F::Metal,dx,.20,.046,.27,.20);
        add(M::Box,F::Seat,0,.415,.75,.28,.035);
        add(M::Box,F::Seat,0,.61,.74,.037,.157,-std::copysign(.235,y));
        break;
    case Type::Bin:
        add(M::Post,F::Metal,0,.35,.235,.235,.35);
        add(M::Taper,F::Planter,0,.715,.257,.257,.045);
        break;
    case Type::Bollard:
        add(M::Post,F::Metal,0,.36,.105,.105,.36);
        add(M::Post,F::Planter,0,.715,.108,.108,.028);
        break;
    }
    double l=x,r=x,d=y,u=y,b=0,t=0;
    for(auto &p:o.parts) {
        l=std::min(l,p.center.x-p.half.x); r=std::max(r,p.center.x+p.half.x);
        d=std::min(d,p.center.y-p.half.y); u=std::max(u,p.center.y+p.half.y);
        t=std::max(t,p.center.z+p.half.z);
    }
    o.center={(l+r)/2,(d+u)/2,(t+b)/2};
    o.half={(r-l)/2,(u-d)/2,(t-b)/2};
    return o;
}
bool belongs(const Plan &p,const StreetProp &o) {
    const auto a=box(o);
    const auto side=std::copysign(1.,o.center.y);
    const auto yNear=std::min(std::abs(a.y0),std::abs(a.y1));
    const auto yFar=std::max(std::abs(a.y0),std::abs(a.y1));
    return std::ranges::any_of(p.roads,[&](const Road &r) {
        return a.x0>=r.a.x+.2 && a.x1<=r.b.x-.2 &&
            yNear>=r.halfWidth+roadMargin-1e-9 &&
            yFar<=r.halfWidth+r.sidewalkWidth-lane+1e-9;
    }) && !reserved(p,a,side);
}
}
std::vector<StreetProp> streetProps(const Plan &p,std::uint64_t seed) {
    std::vector<StreetProp> out;
    auto add=[&](const Road &r,double x,double side,Type t,double v) {
        auto o=make(t,x,side*(r.halfWidth+.50),v);
        if(!belongs(p,o)) return;
        auto a=box(o);
        a.x0-=.18;a.x1+=.18;a.y0-=.08;a.y1+=.08;
        if(std::ranges::none_of(out,[&](const auto &q){return intersects(a,box(q));}))
            out.push_back(std::move(o));
    };
    for(const auto &r:p.roads) for(double side:{-1.,1.}) {
        // A regular rhythm, with slots omitted at protected apertures.
        for(int i=0;;++i) {
            const double x=r.a.x+2.5+7.5*i;
            if(x>=r.b.x-1.) break;
            add(r,x,side,Type::Lamp,0);
        }
        for(int i=0;;++i) {
            const double x=r.a.x+6.25+7.5*i;
            if(x>=r.b.x-1.) break;
            const auto h=hash(seed+std::uint64_t(i+1)*17+std::uint64_t(side>0)*31);
            add(r,x,side,Type::Tree,double(h%8)/7.);
        }
    }
    // Deliberately use the gap between independent shop storefronts.
    if(!p.roads.empty()) {
        const auto &r=p.roads.front();
        add(r,-19.5,-1,Type::Seat,0);
        add(r,-20.6,-1,Type::Bin,0);
        add(r,-18.35,-1,Type::Bollard,0);
    }
    return out;
}
bool streetPropValid(const Plan &p,const std::vector<StreetProp>& props) {
    for(std::size_t i=0;i<props.size();++i) {
        const auto &o=props[i];
        if(!belongs(p,o) || o.parts.empty()) return false;
        for(const auto &part:o.parts)
            if(std::abs(o.center.x-part.center.x)+part.half.x>o.half.x+1e-8 ||
               std::abs(o.center.y-part.center.y)+part.half.y>o.half.y+1e-8 ||
               std::abs(o.center.z-part.center.z)+part.half.z>o.half.z+1e-8)
                return false;
        for(std::size_t j=0;j<i;++j) if(intersects(box(o),box(props[j]))) return false;
    }
    return true;
}
}
