#include "game/vehicles/vehicles.hpp"
#include <cstdlib>
#include <iostream>
using namespace omg::vehicles;
void check(bool b){if(!b) std::abort();}
int main() {
  auto ground=[](float x,float y)->std::optional<float> {
      if(std::abs(y)>8||x>24)return {};return .10f*x-.02f*y;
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
    int tris=0;
    mesh(kind,[&](Vec3 a,Vec3 b,Vec3 c,Rgb col){
       check(std::isfinite(a.x+a.y+a.z+b.x+b.y+b.z+c.x+c.y+c.z+col.r+col.g+col.b));
       const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};
       const float area=std::hypot(u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x);
       check(area>1e-6f);++tris;
    });
    check(tris>600);
  }
  std::cout<<"vehicles: both meshes finite/nondegenerate; deterministic replay, slope support, swept OBB stop, reverse and handbrake all passed\n";
}
