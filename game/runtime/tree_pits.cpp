#include "game/runtime/street_furniture.hpp"
#include "game/settlement/planet_roam.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace omg::settlement::walkable {
namespace {
using XY=glm::dvec2;
struct Corner {
    unsigned index;
    XY local;
    double z{};
};
using Polygon=std::vector<Corner>;
using Triangle=std::array<Corner,3>;

double cross(XY a,XY b) { return a.x*b.y-a.y*b.x; }

bool overlaps(const Triangle &triangle,Rect r) {
    const auto &[a,b,c]=triangle;
    const auto lower=glm::min(a.local,glm::min(b.local,c.local));
    const auto upper=glm::max(a.local,glm::max(b.local,c.local));
    return lower.x<r.x1 && lower.y<r.y1 && upper.x>r.x0 && upper.y>r.y0;
}

// Same clipping operation for measuring support and cutting the pit. Each
// exterior polygon is emitted once. The final interior gives the area removed.
double clip(const Triangle &triangle,Rect r,auto interpolate,auto emit,Polygon *retained=nullptr) {
    Polygon polygon(triangle.begin(),triangle.end());
    const XY lo{r.x0,r.y0},hi{r.x1,r.y1};
    for(int plane=0;plane<4;++plane) {
        const int axis=plane/2;
        auto distance=[&](Corner c) {
            return plane%2 ? hi[axis]-c.local[axis] : c.local[axis]-lo[axis];
        };
        Polygon inside,outside;
        auto a=polygon.back();
        for(auto b:polygon) {
            const double da=distance(a),db=distance(b);
            if((da<0 && db>0) || (da>0 && db<0)) {
                const double t=da/(da-db);
                const Corner cut=interpolate(a,b,t);
                inside.push_back(cut);
                outside.push_back(cut);
            }
            if(db>=0) inside.push_back(b);
            if(db<=0) outside.push_back(b);
            a=b;
        }
        emit(outside);
        if(inside.size()<3) return 0.;
        polygon=std::move(inside);
    }
    double twiceArea=0.;
    for(std::size_t i=2;i<polygon.size();++i)
        twiceArea+=cross(polygon[i-1].local-polygon.front().local,polygon[i].local-polygon.front().local);
    if(retained) *retained=std::move(polygon);
    return .5*std::abs(twiceArea);
}

bool conflicts(const city::Polygon &zone,Rect r) {
    // Convex CCW junction reservation in street coordinates. Test the two
    // box axes, then each supporting line of the junction.
    if(std::ranges::all_of(zone,[&](XY p){return p.x<r.x0;}) ||
       std::ranges::all_of(zone,[&](XY p){return p.x>r.x1;}) ||
       std::ranges::all_of(zone,[&](XY p){return p.y<r.y0;}) ||
       std::ranges::all_of(zone,[&](XY p){return p.y>r.y1;})) return false;
    auto a=zone.back();
    for(auto b:zone) {
        const auto d=b-a;
        const XY far{d.y>0?r.x0:r.x1,d.x>0?r.y1:r.y0};
        if(cross(d,far-a)<0.) return false;
        a=b;
    }
    return true;
}
}

namespace {
struct Frontage {
    std::vector<city::Polygon> zones;
    std::vector<Triangle> slabs;
    Frontage(const Plan &plan,
        const PlanetRoam &roam,const city::Graph &graph,const city::Pavement &surface) {
        for(const auto &junction:graph.intersections) {
            auto &zone=zones.emplace_back();
            for(auto q:junction.exclusion) {
                const auto p=roam.local(q,0.);
                zone.emplace_back(p.x,p.y);
            }
        }
        // Index slab triangles only, in local street metres, before cutting pits.
        const auto &mesh=surface.sidewalks;
        const auto &arterial=plan.roads.front();
        const double extent=arterial.halfWidth+arterial.sidewalkWidth;
        const Rect district{arterial.a.x,-extent,plan.roads.back().b.x,extent};
        for(std::size_t i=0;i<mesh.indices.size();i+=3) {
            if(mesh.vertices[mesh.indices[i]].metalRough.y!=float(city::Paving::slab)) continue;
            Triangle triangle;
            for(unsigned k=0;k<3;++k) {
                const auto id=mesh.indices[i+k];
                const auto q=mesh.vertices[id].position;
                const auto p=roam.local(XY(q),q.z);
                triangle[k]={id,{p.x,p.y},p.z};
            }
            if(overlaps(triangle,district)) slabs.push_back(triangle);
        }
    }
};
}

std::vector<StreetProp> surveyedStreetProps(const Plan &plan,std::uint64_t seed,
        const PlanetRoam &roam,const city::Graph &graph,const city::Pavement &surface) {
    const auto [zones,slabs]=Frontage(plan,roam,graph,surface);
    return streetProps(plan,seed,[&](Rect ground,Rect canopy) {
        Rect strip=ground;
        if(strip.y0>0) {
            strip.y0-=.01;
            strip.y1+=pedestrianLane;
        } else {
            strip.y1+=.01;
            strip.y0-=pedestrianLane;
        }
        if(!roam.clearSidewalk(strip,canopy)) return false;
        for(double x:{strip.x0,strip.x1}) for(double y:{strip.y0,strip.y1}) {
            const auto height=roam.walk(x,y);
            if(!height || std::abs(*height-sidewalkZ)>.00025) return false;
        }
        for(const auto &zone:zones)
            if(conflicts(zone,strip) || conflicts(zone,canopy)) return false;
        double covered=0.;
        for(const auto &triangle:slabs) {
            if(!overlaps(triangle,strip) || std::ranges::any_of(triangle,
                [](Corner c){return std::abs(c.z-sidewalkZ)>.00025;})) continue;
            covered+=clip(triangle,strip,[](Corner a,Corner b,double t) {
                return Corner{a.index,glm::mix(a.local,b.local,t)};
            },[](const Polygon &){});
        }
        const double area=(strip.x1-strip.x0)*(strip.y1-strip.y0);
        return std::abs(covered-area)<1.e-7;
    });
}

std::vector<StreetProp> planetStreetProps(const Plan &plan,std::uint64_t seed,
        const PlanetRoam &roam,const city::Graph &graph,const city::Pavement &surface) {
    const Frontage street(plan,roam,graph,surface);
    return furnishFrontage(plan,seed,[&](Rect base,Rect overhead)->std::optional<StreetSeat>{
        auto strip=base;
        if(strip.y0>0) strip.y1+=planetWalkLane;
        else strip.y0-=planetWalkLane;
        if(!roam.clearSidewalk(strip,overhead)) return {};
        for(const auto &zone:street.zones)
            if(conflicts(zone,strip) || conflicts(zone,overhead)) return {};
        const XY center{.5*(base.x0+base.x1),.5*(base.y0+base.y1)};
        const auto height=roam.walk(center.x,center.y);
        if(!height) return {};
        const auto cut=[](Corner a,Corner b,double t) {
            return Corner{a.index,glm::mix(a.local,b.local,t),std::lerp(a.z,b.z,t)};
        };
        const auto skip=[](const Polygon&){};
        double area=0.,minimum=*height;
        glm::dvec3 sum{};
        Polygon contact;
        // Integrate the actual support plane and collect every clipped corner.
        // An extremum on a seam can be lower than all four footprint corners.
        for(const auto &tri:street.slabs) {
            if(!overlaps(tri,strip)) continue;
            area+=clip(tri,strip,cut,skip);
            if(!overlaps(tri,base)) continue;
            const auto weight=clip(tri,base,cut,skip,&contact);
            if(weight==0.) continue;
            const auto edge=[&](int i){return glm::dvec3(tri[i].local-tri[0].local,tri[i].z-tri[0].z);};
            const auto normal=glm::normalize(glm::cross(edge(1),edge(2)));
            if(normal.z<.994) return {};
            sum+=normal*weight;
            for(const auto &c:contact) minimum=std::min(minimum,c.z);
        }
        if(std::abs(area-(strip.x1-strip.x0)*(strip.y1-strip.y0))>1.e-7) return {};
        const auto n=glm::normalize(sum);
        for(const auto &tri:street.slabs) {
            if(!overlaps(tri,base) || clip(tri,base,cut,skip,&contact)==0.) continue;
            for(const auto &c:contact) {
                const double residual=glm::dot(n,glm::dvec3(c.local-center,c.z-*height));
                if(std::abs(residual)>.0015) return {};
            }
        }
        return StreetSeat{{n.x,n.y,n.z},*height,*height-minimum+.016};
    });
}

namespace {
double cutPaving(Mesh &mesh, Rect pit, bool cutKerb, auto local) {
    double removed=0.;
    std::vector<std::uint32_t> input;
    input.swap(mesh.indices);
    mesh.indices.reserve(input.size());
    for(std::size_t i=0;i<input.size();i+=3) {
        if(cutKerb || mesh.vertices[input[i]].metalRough.y==float(city::Paving::slab)) {
            Triangle triangle;
            for(unsigned k=0;k<3;++k) {
                const auto id=input[i+k];
                triangle[k]={id,local(mesh.vertices[id].position)};
            }
            if(overlaps(triangle,pit)) {
                removed+=clip(triangle,pit,[&](Corner a,Corner b,double t) {
                    Vertex v=mesh.vertices[a.index];
                    const auto &end=mesh.vertices[b.index];
                    v.position=glm::mix(v.position,end.position,float(t));
                    v.uv=glm::mix(v.uv,end.uv,float(t));
                    v.metalRough.x=std::lerp(v.metalRough.x,end.metalRough.x,float(t));
                    mesh.vertices.push_back(v);
                    return Corner{unsigned(mesh.vertices.size()-1),glm::mix(a.local,b.local,t)};
                },[&](const Polygon &outside) {
                    for(std::size_t j=2;j<outside.size();++j)
                        mesh.indices.insert(mesh.indices.end(),{outside[0].index,outside[j-1].index,outside[j].index});
                });
                continue;
            }
        }
        mesh.indices.insert(mesh.indices.end(),{input[i],input[i+1],input[i+2]});
    }
    return removed;
}
}

void openKerb(Mesh &mesh, glm::dvec2 start, glm::dvec2 out, double halfWidth) {
    mesh.subsets.clear();
    const XY left{-out.y,out.x};
    cutPaving(mesh,{0.,-halfWidth,20.,halfWidth},true,[&](glm::vec3 p){
        const auto delta=XY(p)-start;
        return XY(glm::dot(delta,out),glm::dot(delta,left));
    });
}

void cutTreePits(Mesh &mesh,std::span<const StreetProp> props,const glm::mat4 &toStreet) {
    mesh.subsets.clear();
    for(const auto &prop:props) {
        if(prop.mesh!=PropMesh::Tree) continue;
        const double removed=cutPaving(mesh,streetFootprint(prop),false,[&](glm::vec3 p){
            return XY(toStreet*glm::vec4(p,1));
        });
        if(std::abs(removed-4.*pitHalfLength*prop.pitWidth)>1.e-6)
            throw std::logic_error("tree pit does not cut one complete sidewalk opening");
    }
}
}
