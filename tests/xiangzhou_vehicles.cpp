#include "game/xiangzhou/presentation.hpp"
#include <cstdlib>
#include <limits>
#include <iostream>
using namespace omg::vehicles;
void check(bool b){if(!b) std::abort();}
// Inspect the actual painted skin, excluding trim and the windscreen. Along
// its centreline the bumper should have one crest and turn towards the hood
// progressively. A recessed fascia reverses the slope of successive chords.
void checkNose(const omg::xiangzhou::CarMeshes& car,Spec dimensions) {
    const float front=.5f*dimensions.length;
    std::vector<glm::vec3> curve;
    for(const auto& part:car.parts)
        for(const auto& vertex:part.mesh->vertices) {
            const auto& p=vertex.position;
            if(vertex.metalRough.y==9 && std::abs(p.y)<1.e-5f && p.x>front-.88f)
                curve.push_back(p);
        }
    std::ranges::sort(curve,{},&glm::vec3::z);
    check(curve.size()>10);
    const auto peak=std::ranges::max_element(curve,{},&glm::vec3::x);
    check(peak!=curve.begin() && peak->x>front-.03f);
    check(curve.back().x<front-.8f);
    for(std::size_t i=2;i<curve.size();++i) {
        const auto a=curve[i-1]-curve[i-2], b=curve[i]-curve[i-1];
        check(a.z>0 && b.z>0);
        check(a.x*b.z-b.x*a.z>=-1.e-7f);
    }
    const auto leading=std::ranges::find_if(curve,[&](auto point){return point.x<front-.22f;});
    check(leading!=curve.end() && curve.back().z>leading->z+.055f);
}
void checkWeather() {
    const auto flat=[](float,float){return std::optional{0.f};};
    const auto clear=[](Obb){return false;};
    for(bool handbrake:{false,true}) {
        float previous=0;
        for(auto road:{RoadWeather{},RoadWeather{1},RoadWeather{0,1},RoadWeather{0,0,1}}) {
            Vehicle car;
            car.speed=12;
            for(int i=0;i<600 && car.speed>0;++i)
                check(tick(car,{handbrake?0.f:-1.f,0,handbrake},1.f/60,flat,clear,road));
            check(car.speed==0 && car.x>previous);
            std::cout<<(handbrake?"handbrake":"brake")<<" grip="<<grip(road)<<" distance="<<car.x<<'\n';
            previous=car.x;
        }
    }
    Vehicle crawl;
    crawl.speed=.002f;
    check(tick(crawl,{-1},.1f,flat,clear) && crawl.speed==0);
    check(tick(crawl,{-1},.1f,flat,clear) && crawl.speed<0);
    auto drive=[&](RoadWeather road) {
        Vehicle car;
        car.speed=10;
        for(int i=0;i<120;++i) check(tick(car,{1},1.f/60,flat,clear,road));
        return car;
    };
    const RoadWeather gale{0,0,0,0,23};
    const auto a=drive(gale),b=drive(gale),dry=drive({});
    check(a.y>.05f && a.yaw>0 && a.speed<dry.speed && dry.y==0);
    check(a.x==b.x && a.y==b.y && a.yaw==b.yaw);
    check(drive({0,0,0,0,-23}).y==-a.y);
    try { drive({0,0,0,std::numeric_limits<float>::infinity(),0}); std::abort(); }
    catch(const std::invalid_argument&) {}
}
int main() {
  checkWeather();
  auto ground=[](float x,float y)->std::optional<float> {
      if(std::abs(y)>8||x>24)return {};
      return .10f*x-.02f*y;
  };
  Obb wall{13,0,1.8f,.13f,.06f,4.f,2.f};
  auto obstacle=[&](const Obb& b){return overlaps(b,wall);};
  for(auto kind:{Model::electric,Model::trail}) {
    Vehicle a{kind};
    check(support(a,ground));
    auto b=a;
    bool hit=false;
    for(int i=0;i<600;++i) {
      const auto hitA=tick(a,{1,0,false},1.f/120,ground,obstacle);
      const auto hitB=tick(b,{1,0,false},1.f/120,ground,obstacle);
      check(hitA==hitB&&a.x==b.x&&a.y==b.y&&a.z==b.z&&a.yaw==b.yaw&&a.speed==b.speed);
      if(!hitA){hit=true;break;}
    }
    check(hit&&a.x>9.f&&a.x<12.f&&a.speed==0&&!overlaps(bounds(a),wall));
    check(std::abs(a.z-.10f*a.x)<.00002f&&std::abs(a.pitch-std::atan(.10f))<.00002f);
    const float old=a.x;
    for(int i=0;i<60;++i)check(tick(a,{-1,0,false},1.f/120,ground,obstacle));
    check(a.x<old&&a.speed<0);
    for(int i=0;i<60;++i)check(tick(a,{0,0,true},1.f/120,ground,obstacle));
    check(std::abs(a.speed)<.01f);
    const auto car=omg::xiangzhou::car(kind);
    const auto dimensions=spec(kind);
    checkNose(car,dimensions);
    glm::vec3 lo(100),hi(-100);
    std::array<bool,4> supported{};
    unsigned tris=0;
    bool glass=false,paint=false;
    bool windshield=false;
    for (const auto& part:car.parts) {
        const auto& mesh=*part.mesh;
        part.material.validate();
        lo=glm::min(lo,mesh.bounds.minimum);
        hi=glm::max(hi,mesh.bounds.maximum);
        for (std::size_t i=0;i<mesh.indices.size();i+=3) {
            const auto& p=mesh.vertices[mesh.indices[i]];
            const auto& q=mesh.vertices[mesh.indices[i+1]];
            const auto& r=mesh.vertices[mesh.indices[i+2]];
            const auto cross=glm::cross(q.position-p.position,r.position-p.position);
            check(glm::length(cross)>1.e-6f && glm::dot(cross,p.normal+q.normal+r.normal)>0.f);
            // Project the driver's forward ray onto the YZ plane. It must
            // hit a pane, with no roof, pillar or bodywork in its path.
            const auto a1=p.position-car.driverEye;
            const auto e1=q.position-p.position, e2=r.position-p.position;
            if (std::abs(cross.x)>1.e-9f) {
                const auto u=(a1.z*e2.y-a1.y*e2.z)/cross.x;
                const auto v=(a1.y*e1.z-a1.z*e1.y)/cross.x;
                if (u>=0 && v>=0 && u+v<=1 && a1.x+u*e1.x+v*e2.x>0) {
                    check(part.glazing);
                    windshield=true;
                }
            }
            ++tris;
        }
        for (const auto& vertex:mesh.vertices) {
            check(std::abs(glm::length(vertex.normal)-1.f)<1.e-4f);
            check(std::abs(glm::dot(vertex.normal,glm::vec3(vertex.tangent)))<1.e-4f);
            glass|=vertex.metalRough.y==10.f;
            paint|=vertex.metalRough.y==9.f;
            if (vertex.position.z<1.e-5f) {
                check(part.material.normalMap && part.material.ormMap);
                for(unsigned i=0;i<4;++i) {
                    const glm::vec3 contact{(i<2?.5f:-.5f)*dimensions.base,
                                            (i%2==0?.5f:-.5f)*dimensions.track,0};
                    supported[i]|=glm::distance(vertex.position,contact)<1.e-5f;
                }
            }
        }
    }
    check(windshield && glass && paint && tris>600);
    check(std::ranges::all_of(supported,[](bool wheel){return wheel;}));
    const auto volume=bounds(Vehicle{kind});
    const glm::vec3 mid{volume.x,volume.y,volume.z},half{volume.hx,volume.hy,volume.hz};
    check(glm::distance(lo,mid-half)<1.e-5f && glm::distance(hi,mid+half)<1.e-5f);
    std::cout<<"parts="<<car.parts.size()<<" tris="<<tris<<'\n';
  }
  std::cout<<"vehicles: both meshes finite/nondegenerate; deterministic replay, slope support, swept OBB stop, reverse and handbrake all passed\n";
}
