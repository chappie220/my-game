#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace omg::vehicles {
enum class Model { electric, trail };
struct Spec { float length,width,height,base,track,radius,accel,top; };
constexpr Spec spec(Model m) {
    return m==Model::electric ? Spec{3.64f,1.67f,1.48f,2.42f,1.38f,.30f,4.2f,15.f}
                              : Spec{4.18f,1.83f,1.79f,2.61f,1.53f,.37f,3.6f,14.f};
}
struct Vehicle {
    Model model=Model::electric;
    float x=0,y=0,z=0,yaw=0,speed=0,steer=0,pitch=0,roll=0;
};
struct RoadWeather { float wetness{}, snow{}, glaze{}, windX{}, windY{}; };
inline float grip(RoadWeather road) {
    return std::min({std::lerp(1.f,.72f,road.wetness),std::lerp(1.f,.48f,road.snow),
                     std::lerp(1.f,.22f,road.glaze)});
}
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
bool tick(Vehicle& v,Input in,float dt,Ground&& ground,Occupied&& occupied,RoadWeather road={}) {
    if(!(road.wetness>=0 && road.wetness<=1 && road.snow>=0 && road.snow<=1 &&
         road.glaze>=0 && road.glaze<=1 && std::isfinite(road.windX) && std::isfinite(road.windY)))
        throw std::invalid_argument("invalid road weather");
    const float mu=grip(road);
    if(!(dt>0.f&&dt<=.10f)||!std::isfinite(in.throttle)||!std::isfinite(in.turn))
        throw std::invalid_argument("invalid vehicle step");
    auto p=spec(v.model);
    int n=std::max(1,static_cast<int>(std::ceil(dt*200.f)));
    float h=dt/static_cast<float>(n);
    // Sample intent once per input tick. A braking command must not
    // turn into reverse throttle during the remaining contact substeps.
    const float gas=std::clamp(in.throttle,-1.f,1.f);
    const bool braking=gas*v.speed<0.f;
    const float drive=mu*gas*(braking?7.5f:p.accel);
    for(int i=0;i<n;++i) {
        Vehicle next=v;
        // Dynamic pressure on the side panel, with tyre resistance at low speed.
        const float c=std::cos(v.yaw),s=std::sin(v.yaw);
        const float cross=c*road.windY-s*road.windX;
        const float gust=std::copysign(std::max(0.f,std::abs(cross)-10.f),cross);
        const float force=.613f*p.length*p.height*gust*std::abs(gust);
        const float slip=force/1550.f*std::min(1.f,std::abs(v.speed)/6.f)/mu;
        const float head=std::max(0.f,-std::copysign(1.f,v.speed)*(c*road.windX+s*road.windY));
        const float drag=.00032f*(head*(head+2.f*std::abs(v.speed))+.5f*gust*gust);
        float rolling=.6f+.052f*v.speed*v.speed+(in.handbrake?10.f*mu:0.f)+drag;
        float speed=v.speed+drive*h;
        speed=std::copysign(std::max(0.f,std::abs(speed)-rolling*h),speed);
        if(braking && speed*gas>0.f) speed=0.f;
        next.speed=std::clamp(speed,-4.f,p.top);
        float desired=std::clamp(in.turn,-1.f,1.f)*.55f/(1.f+.086f*std::abs(next.speed));
        next.steer=v.steer+std::clamp(desired-v.steer,-2.7f*h,2.7f*h);
        float dyaw=(mu*next.speed*std::tan(next.steer)+.12f*slip)/p.base*h;
        next.x+=std::cos(v.yaw+dyaw*.5f)*next.speed*h-s*.23f*slip*h;
        next.y+=std::sin(v.yaw+dyaw*.5f)*next.speed*h+c*.23f*slip*h;
        next.yaw=std::remainder(v.yaw+dyaw,6.28318530718f);
        if(!support(next,ground)||std::abs(next.z-v.z)>.24f||occupied(bounds(next))) {
            v.speed=0;
            return false;
        }
        v=next;
    }
    return true;
}
} // namespace omg::vehicles
