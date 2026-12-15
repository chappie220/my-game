#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace omg::vehicles {
enum class Model { electric, trail };
struct Vec3 { float x,y,z; };
struct Spec { float length,width,height,base,track,radius,accel,top; };
constexpr Spec spec(Model m) {
    return m==Model::electric ? Spec{3.64f,1.67f,1.48f,2.42f,1.38f,.30f,4.2f,15.f}
                              : Spec{4.18f,1.83f,1.79f,2.61f,1.53f,.37f,3.6f,14.f};
}
struct Vehicle {
    Model model=Model::electric;
    float x=0,y=0,z=0,yaw=0,speed=0,steer=0,pitch=0,roll=0;
};
struct Input { float throttle=0,turn=0; bool handbrake=false; };
struct Obb { float x,y,z,yaw,hx,hy,hz; };
inline Obb bounds(const Vehicle& v) {
    auto p=spec(v.model);
    const float extra=(std::abs(std::sin(v.pitch))*p.length+std::abs(std::sin(v.roll))*p.width)*.5f;
    return {v.x,v.y,v.z+p.height*.5f,v.yaw,p.length*.5f,p.width*.5f,p.height*.5f+extra};
}
inline bool footprintOverlap(const Obb& a,const Obb& b) {
    float dx=b.x-a.x,dy=b.y-a.y;
    const float reach=a.hx+a.hy+b.hx+b.hy;
    if(std::abs(dx)>reach||std::abs(dy)>reach) return false;
    for(float t:{a.yaw,a.yaw+1.57079632679f,b.yaw,b.yaw+1.57079632679f}) {
        const auto radius=[t](const Obb& o) {
            return o.hx*std::abs(std::cos(t-o.yaw))+o.hy*std::abs(std::sin(t-o.yaw));
        };
        if(std::abs(dx*std::cos(t)+dy*std::sin(t))>=radius(a)+radius(b)) return false;
    }
    return true;
}
inline bool overlaps(const Obb& a,const Obb& b) {
    return std::abs(a.z-b.z)<a.hz+b.hz && footprintOverlap(a,b);
}
template<class Ground>
bool support(Vehicle& v,Ground&& ground) {
    auto p=spec(v.model);
    const float c=std::cos(v.yaw),s=std::sin(v.yaw);
    std::array<float,4> h{};
    for(int i=0;i<4;++i) {
        const float x=(i<2 ? 1.f:-1.f)*p.base*.5f;
        const float y=(i%2==0 ? 1.f:-1.f)*p.track*.5f;
        auto g=ground(v.x+x*c-y*s,v.y+x*s+y*c);
        if(!g) return false;
        if(!std::isfinite(*g)) throw std::logic_error("non-finite vehicle support");
        h[i]=*g;
    }
    float front=(h[0]+h[1])*.5f,rear=(h[2]+h[3])*.5f;
    float left=(h[0]+h[2])*.5f,right=(h[1]+h[3])*.5f;
    if(std::abs(front-rear)>.55f*p.base||std::abs(left-right)>.42f*p.track||
       std::abs(h[0]+h[3]-h[1]-h[2])>.40f) return false;
    v.z=(front+rear)*.5f;
    v.pitch=std::atan2(front-rear,p.base);
    v.roll=std::atan2(left-right,p.track);
    return true;
}
// Small swept substeps keep contact stable near door jambs and thin street props.
// Ground must return an empty optional outside the public drivable surface.
template<class Ground,class Occupied>
bool tick(Vehicle& v,Input in,float dt,Ground&& ground,Occupied&& occupied) {
    if(!(dt>0.f&&dt<=.10f)||!std::isfinite(in.throttle)||!std::isfinite(in.turn))
        throw std::invalid_argument("invalid vehicle step");
    auto p=spec(v.model);
    int n=std::max(1,static_cast<int>(std::ceil(dt*200.f)));
    float h=dt/static_cast<float>(n);
    for(int i=0;i<n;++i) {
        Vehicle next=v;
        const float gas=std::clamp(in.throttle,-1.f,1.f);
        const bool opposite=gas*v.speed<-.01f;
        float drive=gas*(opposite?7.5f:p.accel);
        float rolling=.6f+.052f*v.speed*v.speed+(in.handbrake?10.f:0.f);
        float speed=v.speed+drive*h;
        speed=std::copysign(std::max(0.f,std::abs(speed)-rolling*h),speed);
        if(opposite&&speed*v.speed<0) speed=0;
        next.speed=std::clamp(speed,-4.f,p.top);
        float desired=std::clamp(in.turn,-1.f,1.f)*.55f/(1.f+.086f*std::abs(next.speed));
        next.steer=v.steer+std::clamp(desired-v.steer,-2.7f*h,2.7f*h);
        float dyaw=next.speed*std::tan(next.steer)/p.base*h;
        next.x+=std::cos(v.yaw+dyaw*.5f)*next.speed*h;
        next.y+=std::sin(v.yaw+dyaw*.5f)*next.speed*h;
        next.yaw=std::remainder(v.yaw+dyaw,6.28318530718f);
        if(!support(next,ground)||std::abs(next.z-v.z)>.24f||occupied(bounds(next))) {
            v.speed=0;
            return false;
        }
        v=next;
    }
    return true;
}
struct Rgb { float r,g,b; bool glazing{}; };
template<class Emit>
void mesh(Model m,Emit&& emit) {
    const Spec p=spec(m);
    const bool e=m==Model::electric;
    const Rgb paint=e ? Rgb{.23f,.57f,.64f}:Rgb{.46f,.49f,.30f};
    constexpr Rgb glass{.31f,.49f,.57f,true},trim{.055f,.063f,.066f},rubber{.026f,.027f,.028f},
        rim{.48f,.52f,.55f},head{.88f,.91f,.83f},tail{.72f,.095f,.060f};
    auto quad=[&](Vec3 a,Vec3 b,Vec3 c,Vec3 d,Rgb col){emit(a,b,c,col);emit(a,c,d,col);};
    // Sculpted cross-sections: rounded lower sills, shoulder, tapered glazing and roof.
    struct Section { float x,half,floor,shoulder,top,roof; };
    auto ring=[](Section v) {return std::array<Vec3,8>{{
        {v.x,-v.half*.85f,v.floor},{v.x,v.half*.85f,v.floor},
        {v.x,v.half,v.floor+.18f},{v.x,v.half,v.shoulder},
        {v.x,v.roof,v.top},{v.x,-v.roof,v.top},
        {v.x,-v.half,v.shoulder},{v.x,-v.half,v.floor+.18f}
    }};};
    const float l=p.length*.5f,w=p.width*.5f,z=p.height;
    const std::array<Section,8> secs{{
        {-l,w*.71f,.36f,.63f,.70f,w*.63f},{-.93f*l,w*.92f,.26f,.78f,.86f,w*.79f},
        {-.70f*l,w*.97f,.23f,.86f,e?1.05f:1.41f,w*.76f},
        {-.48f*l,w,.22f,.89f,z-.035f,w*.75f},
        {.22f*l,w,.22f,.89f,z,w*.74f},
        {.52f*l,w*.99f,.23f,.87f,.94f,w*.86f},
        {.92f*l,w*.91f,.28f,.75f,.80f,w*.77f},{l,w*.72f,.36f,.61f,.68f,w*.62f}}};
    for(std::size_t j=1;j<secs.size();++j) {
        const auto a=ring(secs[j-1]),b=ring(secs[j]);
        for(std::size_t i=0;i<8;++i) {
            const auto k=(i+1)%8;
            const bool sideGlass=(i==3||i==5)&&(j>=3&&j<=5);
            const bool windscreen=i==4&&(j==3||j==5);
            if(!sideGlass&&!windscreen) {
                quad(a[i],a[k],b[k],b[i],i==0?trim:paint);
                continue;
            }
            // Replace the painted center of the panel, rather than adding
            // a tinted coplanar overlay over an opaque roof.
            auto mix=[](Vec3 u,Vec3 v,float t){return Vec3{
                std::lerp(u.x,v.x,t),std::lerp(u.y,v.y,t),std::lerp(u.z,v.z,t)};};
            const auto mid=[&](float u,float v){
                return mix(mix(a[i],a[k],u),mix(b[i],b[k],u),v);
            };
            const std::array<Vec3,4> rimPts{mid(.07f,.055f),mid(.93f,.055f),mid(.93f,.945f),mid(.07f,.945f)};
            const std::array<Vec3,4> panelPts{a[i],a[k],b[k],b[i]};
            for(std::size_t e0=0;e0<4;++e0){
                const auto next=(e0+1)%4;
                quad(panelPts[e0],panelPts[next],rimPts[next],rimPts[e0],paint);
            }
            quad(rimPts[0],rimPts[1],rimPts[2],rimPts[3],glass);
        }
    }
    for(int end:{-1,1}) {
        const auto r=ring(end<0?secs.front():secs.back());
        for(std::size_t i=1;i<7;++i)
            if(end<0) emit(r[0],r[i+1],r[i],trim); else emit(r[0],r[i],r[i+1],trim);
        const float x=end*(l+.002f);
        for(int side:{-1,1}) {
            const float y=side*w*.49f, y0=y-w*.16f,y1=y+w*.16f;
            if(end>0) quad({x,y0,.54f},{x,y1,.54f},{x,y1,.605f},{x,y0,.625f},head);
            else quad({x,y1,.54f},{x,y0,.54f},{x,y0,.63f},{x,y1,.645f},tail);
        }
    }
    for(int ax:{-1,1}) for(int side:{-1,1}) {
        const float x=ax*p.base*.5f,y=side*p.track*.5f,r=p.radius;
        auto tire=[&](float angle,float off,float radial) {return Vec3{
            x+std::cos(angle)*r*radial,y+side*off,r+std::sin(angle)*r*radial};};
        auto face=[&](Vec3 a,Vec3 b,Vec3 c,Vec3 d,Rgb col) {
            if(side>0) quad(a,d,c,b,col);else quad(a,b,c,d,col);
        };
        constexpr int divisions=16;
        for(int i=0;i<divisions;++i) {
            float a=i*6.28318530718f/divisions,b=(i+1)*6.28318530718f/divisions;
            face(tire(a,-.105f,.86f),tire(b,-.105f,.86f),tire(b,-.077f,1),tire(a,-.077f,1),rubber);
            face(tire(a,-.077f,1),tire(b,-.077f,1),tire(b,.077f,1),tire(a,.077f,1),rubber);
            face(tire(a,.077f,1),tire(b,.077f,1),tire(b,.113f,.89f),tire(a,.113f,.89f),rubber);
            face(tire(a,.113f,.89f),tire(b,.113f,.89f),tire(b,.115f,.59f),tire(a,.115f,.59f),rubber);
            Vec3 c{x,y+side*.118f,r};
            if(side>0) emit(c,tire(b,.115f,.59f),tire(a,.115f,.59f),rim);
            else emit(c,tire(a,.115f,.59f),tire(b,.115f,.59f),rim);
        }
    }
}
} // namespace omg::vehicles
