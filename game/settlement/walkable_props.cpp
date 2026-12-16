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
    return {o.center.x-pitHalfLength,o.center.y-pitHalfWidth,
            o.center.x+pitHalfLength,o.center.y+pitHalfWidth};
}

namespace {
Rect overhead(const StreetProp &o) {
    const double x=o.center.x,y=o.center.y;
    if(o.mesh==PropMesh::Tree) {
        const auto form=treeForm(o.variation);
        const double r=std::max(form.radiusX,form.radiusY);
        return {x-r,y-r,x+r,y+r};
    }
    const double end=y-std::copysign(armReach+.8,y);
    return {x-.22,std::min(y,end)-.1,x+.22,std::max(y,end)+.1};
}
bool belongs(const Plan &p,const StreetProp &o) {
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
            yNear>=r.halfWidth+roadMargin && yFar<=r.halfWidth+r.sidewalkWidth-pedestrianLane;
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
