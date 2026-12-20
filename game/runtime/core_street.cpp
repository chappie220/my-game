#include "game/runtime/core_street.hpp"
#include "game/runtime/street_furniture.hpp"
#include "game/settlement/street_crossing.hpp"
#include "game/runtime/surface_maps.hpp"
#include "game/runtime/city_maps.hpp"
#include "game/settlement/walkable_terrain.hpp"
#include "game/settlement/xiangzhou_site.hpp"

namespace omg::settlement::walkable {
namespace {
using city::Paving;
using V = glm::vec3;

// Each quad spans a longitudinal station interval and a transverse profile.
// Share the contact elevations with PlanetRoam and the curb with city::pave.
struct Strip {
    Mesh mesh;
    void quad(V a,V b,V c,V d,Paving surface,float low,float high,
              bool edgeLine=true,V paint=city::whitePaint) {
        const auto first=unsigned(mesh.vertices.size());
        const auto tangent=glm::normalize((b-a)+(d-c));
        const auto n=glm::normalize(glm::cross(tangent,(c-a)+(d-b)));
        auto emit=[&](V p,float t) {
            const V color=surface==Paving::asphalt ? V{1,.093f*edgeLine,1} :
                          surface==Paving::slab ? city::slabTint : surface==Paving::stripe ? paint : V{1};
            mesh.vertices.push_back({p,n,color,{t,float(surface)},{p.x,p.y},{tangent,1.f}});
        };
        emit(a,low); emit(b,low);
        emit(c,high); emit(d,high);
        for (auto i : {0,1,2,2,1,3}) mesh.indices.push_back(first+i);
    }
    void span(float x0,float x1,float y0,float z0,float y1,float z1,Paving surface,
              float low=0,float high=0) {
        quad({x0,y0,z0},{x1,y0,z0},{x0,y1,z1},{x1,y1,z1},surface,low,high);
    }
    void finish(std::vector<Draw> &out, const Material &mat, bool casts) {
        mesh.finalize();
        auto count = unsigned(mesh.indices.size());
        out.push_back({std::make_shared<Mesh>(std::move(mesh)),0,count,true,casts,glm::mat4(1),mat});
    }
};
}

void appendCoreStreet(std::vector<Draw> &out, const Plan &district, bool parking, bool surveyed,
                      std::span<const StreetProp> props) {
    Strip asphalt, paving, ground;
    const auto cut = districtTerrainBounds(district);
    auto fill = [&](double x0, double x1, double lo, double hi) {
        if (x0 >= x1 || lo >= hi) return;
        const auto &road = x0 < district.roads.front().b.x ? district.roads.front() : district.roads.back();
        const auto edge = road.halfWidth + road.sidewalkWidth;
        const bool beside = x0 >= district.roads.front().a.x && x1 <= district.roads.back().b.x;
        const auto distance = [&](double y) { return beside ? std::abs(y)-edge : 3.; };
        ground.span(x0,x1,lo,-.09f,hi,-.09f,Paving::meadow,distance(lo),distance(hi));
    };
    auto land = [&](double lo,double hi,double a,double b) {
        const auto x0=std::max(lo,cut.x0),x1=std::min(hi,cut.x1);
        const auto y0=std::max(a,cut.y0),y1=std::min(b,cut.y1);
        if(x0>=x1 || y0>=y1) {fill(lo,hi,a,b);return;}
        fill(lo,x0,a,b); fill(x1,hi,a,b);
        fill(x0,x1,a,y0); fill(x0,x1,y1,b);
    };
    land(-66,district.roads.front().a.x,-47,47);
    land(district.roads.back().b.x,85,-47,47);
    const auto stripe=[&](Rect r,V tint=city::whitePaint) {
        const float x0=r.x0,x1=r.x1,y0=r.y0,y1=r.y1;
        asphalt.quad({x0,y0,-.054f},{x1,y0,-.054f},{x0,y1,-.054f},{x1,y1,-.054f},
                     Paving::stripe,y0/city::frontageLane,y1/city::frontageLane,true,tint);
    };
    for (const auto &road : district.roads) {
        const float l=road.a.x, r=road.b.x, w=road.halfWidth;
        // Compute the verge distance before rounding the boundary to float.
        // Negative meadow distances select raw survey colours in mesh.frag.
        const double edge=road.halfWidth+road.sidewalkWidth;
        land(l,r,-47,-edge);
        land(l,r,edge,47);
        if (surveyed) {
            fill(l,r,-edge,edge);
        } else {
            const float outer=float(edge);
            float x0=l;
            const auto sweep=[&](float x1) {
                const auto a=frontageSection(x0,w,road.sidewalkWidth);
                const auto b=frontageSection(x1,w,road.sidewalkWidth);
                const auto station=.5*(x0+x1);
                const bool edgeLine=station<stopWest || station>stopEast;
                const bool landing=station>crossingWest && station<crossingEast;
                asphalt.quad({x0,-w,-.057f},{x1,-w,-.057f},{x0,w,-.057f},{x1,w,-.057f},
                             Paving::asphalt,-1,1,edgeLine);
                for(float side:{-1.f,1.f}) {
                    const auto face=[&](V p,V q,V u,V v,Paving surface,float low,float high) {
                        if(side>0) paving.quad(p,q,u,v,surface,low,high);
                        else paving.quad(u,v,p,q,surface,high,low);
                    };
                    const auto point=[&](float x,const city::RoadSection &section,city::KerbSection k) {
                        return V{x,float(side*(w+section.kerb*k.across)),float(-.057+section.rise*k.rise)};
                    };
                    for(unsigned i=1;i<std::size(city::kerbProfile);++i) {
                        const auto lo=city::kerbProfile[i-1],hi=city::kerbProfile[i];
                        face(point(x0,a,lo),point(x1,b,lo),point(x0,a,hi),point(x1,b,hi),
                             Paving::kerb,lo.rise,hi.rise);
                    }
                    const auto rim=city::kerbProfile[std::size(city::kerbProfile)-1];
                    const auto p=point(x0,a,rim),q=point(x1,b,rim);
                    const V u{x0,side*outer,p.z},v{x1,side*outer,q.z};
                    face(p,q,u,v,Paving::slab,landing?1.f:0.f,
                         landing?1.f+std::abs(u.y-p.y):0.f);
                    face(u,v,{x0,u.y,-.09f},{x1,v.y,-.09f},Paving::kerb,1,0);
                }
                x0=x1;
            };
            if(l<0) for(double x:crossingCuts) sweep(float(x));
            sweep(r);
        }
        if (l<0) {
            if(!surveyed) {
                const auto divider=[&](double a,double b) {
                    stripe({a,-city::dividerHalf,b,city::dividerHalf},city::yellowPaint);
                };
                divider(stopWest-city::solidLength,stopWest);
                divider(stopEast,stopEast+city::solidLength);
                for(double x=stopWest-city::solidLength-3.;x>l;x-=6.)
                    divider(std::max(x-3.,double(l)),x);
                const auto end=district.roads.back().b.x;
                for(double x=stopEast+city::solidLength+3.;x<end;x+=6.)
                    divider(x,std::min(x+3.,end));
            }
            for(const auto &mark:crossingPaint) stripe(mark);
            if (parking) {
                for (const Point p : parkingBays) {
                    for (auto x : {p.x-bayHalfLength,p.x+bayHalfLength}) stripe({x-.025,p.y-1.10,x+.025,p.y+1.10});
                    const double y=p.y+(p.y<0?1.10:-1.10);
                    stripe({p.x-bayHalfLength,y-.025,p.x+bayHalfLength,y+.025});
                }
            }
        }
    }
    // The survey joins its own edges and corner arcs to the lots.
    if (!surveyed) for (const auto &lot:district.parcels) {
        const auto a=forecourt(district,lot);
        paving.span(a.x0,a.x1,a.y0,sidewalkZ,a.y1,sidewalkZ,Paving::slab);
    }
    ground.finish(out,env::meadow(),false);
    if (surveyed) env::cityPaving(asphalt.mesh);
    asphalt.finish(out,surveyed ? env::cityAtlas() : env::asphalt(),false);
    if (!surveyed) {
        cutTreePits(paving.mesh,props,glm::mat4(1.f));
        paving.finish(out,env::concrete(),true);
    }
}
} // namespace omg::settlement::walkable
