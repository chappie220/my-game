#include "creator.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
namespace omg::character {
namespace {
using V=std::array<float,3>;
V add(V a,V b){return {a[0]+b[0],a[1]+b[1],a[2]+b[2]};}
V mul(V a,float s){return {a[0]*s,a[1]*s,a[2]*s};}
V sub(V a,V b){return add(a,mul(b,-1));}
V cross(V a,V b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
V normal(V a){float n=std::hypot(a[0],a[1],a[2]);return n>1e-12f?mul(a,1/n):V{0,0,1};}
float bump(float x,float width){auto t=std::clamp(1-std::abs(x)/width,0.f,1.f);return t*t*(3-2*t);}
struct Slice{float z,x,y,w,d;};
using RGB=V;
constexpr auto names=std::to_array({"Face width","Jawline","Nose bridge","Eye spacing","Eye shape","Height","Build","Hairstyle","Skin tone","Top color","Trouser color","Hair color"});
constexpr std::array<RGB,6> skins={{{.61f,.34f,.22f},{.78f,.49f,.36f},{.47f,.24f,.14f},{.31f,.15f,.09f},{.88f,.61f,.49f},{.67f,.42f,.25f}}};
constexpr std::array<RGB,6> cloth={{{.12f,.25f,.31f},{.32f,.14f,.12f},{.24f,.29f,.15f},{.65f,.57f,.43f},{.19f,.17f,.30f},{.27f,.29f,.31f}}};
constexpr std::array<RGB,6> hair={{{.029f,.021f,.019f},{.12f,.060f,.032f},{.34f,.19f,.071f},{.23f,.075f,.038f},{.48f,.39f,.29f},{.063f,.05f,.042f}}};
V shade(V c,float m){return mul(c,m);}
struct Builder {
    Mesh out;
    std::uint32_t point(V v,V c){out.vertices.push_back({v,{},c});return static_cast<std::uint32_t>(out.vertices.size()-1);}
    void tri(std::uint32_t a,std::uint32_t b,std::uint32_t c){
        V n=cross(sub(out.vertices[b].position,out.vertices[a].position),sub(out.vertices[c].position,out.vertices[a].position));
        if(std::hypot(n[0],n[1],n[2])<1e-10f)return;
        out.indices.insert(out.indices.end(),{a,b,c});
        for(auto i:{a,b,c})out.vertices[i].normal=add(out.vertices[i].normal,n);
    }
    template<class Shape,class Paint>
    void loft(std::span<const Slice> s,unsigned sides,Shape shape,Paint paint){
        auto base=static_cast<std::uint32_t>(out.vertices.size());
        for(auto r:s)for(unsigned j=0;j<sides;++j){
            float a=2*std::numbers::pi_v<float>*static_cast<float>(j)/static_cast<float>(sides);
            auto p=shape(r,a);
            point(p,paint(p,a));
        }
        for(unsigned i=1;i<s.size();++i)for(unsigned j=0;j<sides;++j){
            unsigned k=(j+1)%sides;
            unsigned a=base+(i-1)*sides+j,b=base+(i-1)*sides+k,c=base+i*sides+j,d=base+i*sides+k;
            tri(a,b,c);tri(b,d,c);
        }
        // Use each ring centroid, including when a pose rotates its cross-section.
        auto cap=[&](unsigned row,bool top){
            V p{};for(unsigned j=0;j<sides;++j)p=add(p,out.vertices[base+row*sides+j].position);
            p=mul(p,1.f/static_cast<float>(sides));auto center=point(p,paint(p,0));
            for(unsigned j=0;j<sides;++j){unsigned a=base+row*sides+j,b=base+row*sides+(j+1)%sides;if(top)tri(center,a,b);else tri(center,b,a);}
        };
        cap(0,false);cap(static_cast<unsigned>(s.size()-1),true);
    }
};
V elliptical(Slice s,float a){return {s.x+s.w*std::cos(a),s.y+s.d*std::sin(a),s.z};}
V pivot(V p,float z,float a){float d=p[2]-z,y=p[1];return {p[0],std::cos(a)*y-std::sin(a)*d,z+std::sin(a)*y+std::cos(a)*d};}
}
const char* label(Field f) noexcept {auto i=static_cast<unsigned>(f);return i<names.size()?names[i]:"";}
int maximum(Field f) noexcept {auto i=static_cast<unsigned>(f);return i<7?20:i==7?3:i<names.size()?5:0;}
bool valid(const Profile& p) noexcept {
    for(unsigned i=0;i<p.values.size();++i){auto f=static_cast<Field>(i);if(p.values[i]<(i<7?-10:0)||p.values[i]>(i<7?10:maximum(f)))return false;}
    return true;
}
void adjust(Profile& p,Field f,int d) noexcept {
    auto i=static_cast<unsigned>(f);if(i>=p.values.size())return;
    if(i<7)p.values[i]=static_cast<int>(std::clamp(static_cast<long long>(p.values[i])+d,-10LL,10LL));
    else {int n=maximum(f)+1;p.values[i]=((p.values[i]%n+d%n)%n+n)%n;}
}
Profile randomize(std::uint64_t seed) noexcept {
    Profile p;
    for(unsigned i=0;i<p.values.size();++i){
        seed+=0x9e3779b97f4a7c15ULL;auto x=seed;
        x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;x=(x^(x>>27))*0x94d049bb133111ebULL;x^=x>>31;
        p.values[i]=static_cast<int>(x%static_cast<unsigned>(maximum(static_cast<Field>(i))+1))-(i<7?10:0);
    }
    return p;
}
Mesh mesh(const Profile& input,Pose pose){
    const Profile p=valid(input)?input:Profile{};
    auto t=[&](unsigned i){return static_cast<float>(p.values[i])*.1f;};
    const auto skin=skins[p.values[8]], shirt=cloth[p.values[9]], pants=shade(cloth[(p.values[10]+5)%6],.55f), locks=hair[p.values[11]];
    auto gait=std::isfinite(pose.gait_phase)&&std::isfinite(pose.gait_weight)?std::sin(pose.gait_phase)*std::clamp(pose.gait_weight,0.f,1.f):0.f;
    Builder b; b.out.vertices.reserve(4000);b.out.indices.reserve(23500);
    auto fabric=[&](V c){return [=](V q,float a){return shade(c,.94f+.035f*std::cos(6*a)+.025f*std::cos(61*q[2]+2*a));};};
    auto flat=[](V c){return [=](V,float){return c;};};
    const Slice shirt_rings[]={{.84f,0,-.015f,.154f,.089f},{.91f,0,-.01f,.15f,.09f},{1.02f,0,-.005f,.129f,.083f},{1.14f,0,0,.146f,.095f},{1.22f,0,.003f,.166f,.097f},{1.29f,0,.004f,.190f,.080f},{1.34f,0,0,.156f,.067f},{1.355f,0,.006f,.071f,.048f}};
    b.loft(shirt_rings,28,elliptical,fabric(shirt));
    const Slice neck[]={{1.33f,0,.009f,.060f,.049f},{1.375f,0,.012f,.051f,.047f},{1.45f,0,.016f,.052f,.048f}};
    b.loft(neck,20,elliptical,flat(skin));
    const Slice skull[]={{1.409f,0,.024f,.026f,.039f},{1.427f,0,.019f,.046f,.055f},{1.445f,0,.012f,.063f,.066f},{1.465f,0,.009f,.074f,.076f},{1.486f,0,.008f,.080f,.081f},{1.507f,0,.006f,.084f,.084f},{1.526f,0,.003f,.084f,.088f},{1.544f,0,0,.085f,.090f},{1.560f,0,-.003f,.085f,.092f},{1.58f,0,-.006f,.082f,.089f},{1.61f,0,-.009f,.077f,.084f},{1.637f,0,-.011f,.056f,.068f},{1.657f,0,-.014f,.021f,.036f}};
    auto head=[&](Slice r,float a){
        V q=elliptical(r,a);q[0]*=(1+.14f*t(0)+.18f*t(1)*bump(q[2]-1.446f,.055f));
        const auto x=q[0],z=q[2],ex=.034f+.009f*t(3);
        if(std::sin(a)>0){
            q[1]+=(.031f+.010f*t(2))*bump(x,.027f)*bump(z-1.507f,.053f);
            q[1]-=.009f*bump(std::abs(x)-ex,.025f)*bump(z-1.544f,.018f);
            q[1]+=.006f*bump(std::abs(x)-.055f,.026f)*bump(z-1.504f,.029f);
            q[1]+=.005f*bump(x,.033f)*bump(z-1.464f,.014f);
        }
        return q;
    };
    b.loft(skull,64,head,[&](V q,float a){
        float mouth=bump(q[0],.030f)*bump(q[2]-1.465f,.005f)*std::max(0.f,std::sin(a));
        return shade(skin,1-.31f*mouth);
    });
    for(float side:{-1.f,1.f}){
        auto ex=side*(.034f+.009f*t(3));
        auto eye=[&](float w,float h,V c,float depth){
            auto idx=b.point({ex,.083f+depth,1.543f},c);
            for(int j=0;j<16;++j){
                float a=static_cast<float>(j)*std::numbers::pi_v<float>/8;
                b.point({ex+w*std::cos(a),.080f+depth,1.543f+h*std::sin(a)+side*.10f*w*std::cos(a)},c);
            }
            for(unsigned j=0;j<16;++j)b.tri(idx,idx+1+(j+1)%16,idx+1+j);
        };
        eye(.015f,.0045f+.0014f*t(4),{.75f,.70f,.65f},0);
        eye(.0045f,.004f,{.14f,.082f,.05f},.0025f);
        eye(.0019f,.0020f,{.019f,.017f,.016f},.0055f);
        const Slice ear[]={{1.477f,side*.078f,-.004f,.009f,.009f},{1.494f,side*.086f,-.006f,.014f,.012f},{1.521f,side*.087f,-.007f,.012f,.013f},{1.54f,side*.081f,-.008f,.006f,.006f}};
        b.loft(ear,12,elliptical,[&](V q,float){return shade(skin,.86f+.14f*bump(q[2]-1.512f,.025f));});
    }
    const int style=p.values[7];
    if(style!=3){
        const Slice scalp[]={{1.552f,0,-.004f,.090f,.098f},{1.577f,0,-.006f,.091f,.099f},{1.613f,0,-.01f,.084f,.092f},{1.651f,0,-.015f,.065f,.078f},{1.673f,0,-.017f,.019f,.032f}};
        b.loft(scalp,48,[=](Slice r,float a){
            V q=elliptical(r,a);const float s=std::sin(a);
            const float border=bump(r.z-1.552f,.069f);
            q[2]+=border*(.033f*std::max(0.f,s)-(.029f+.016f*static_cast<float>(style))*std::max(0.f,-s));
            q[2]+=(style==0?.009f:style==1?.019f:.032f)*bump(r.z-1.66f,.08f)*(1+.40f*std::cos(2*a));
            q[0]+=style==2?.012f*std::sin(a)*bump(r.z-1.64f,.085f):0;
            return q;
        },[=](V q,float a){return shade(locks,.82f+.11f*std::cos(19*a+35*q[2])+.12f*std::cos(5*a));});
    }
    for(float side:{-1.f,1.f}){
        auto arm=[=](Slice r,float a){auto q=elliptical(r,a);return pivot(q,1.29f,pose.seated?.78f:-side*gait*.41f);};
        const Slice sleeves[]={{1.12f,side*.210f,0,.049f,.054f},{1.16f,side*.202f,0,.054f,.056f},{1.24f,side*.184f,0,.063f,.064f},{1.30f,side*.166f,0,.055f,.064f}};
        b.loft(sleeves,20,arm,fabric(shirt));
        const Slice arms[]={{.815f,side*.240f,.004f,.024f,.022f},{.835f,side*.237f,0,.033f,.019f},{.885f,side*.232f,0,.029f,.023f},{.910f,side*.230f,0,.025f,.025f},{.972f,side*.227f,0,.037f,.032f},{1.024f,side*.224f,0,.041f,.038f},{1.078f,side*.217f,0,.041f,.039f},{1.14f,side*.209f,0,.047f,.052f}};
        b.loft(arms,20,arm,flat(skin));
        auto leg=[=](Slice r,float a){
            auto q=elliptical(r,a);
            if(pose.seated)return pivot(pivot(q,.445f,r.z<.445f?-1.21f:0.f),.88f,1.21f);
            return pivot(pivot(q,.445f,r.z<.445f?-.45f*std::max(0.f,-side*gait):0.f),.88f,side*gait*.34f);
        };
        const Slice leg_rings[]={{.081f,side*.097f,0,.048f,.045f},{.13f,side*.098f,0,.054f,.055f},{.27f,side*.101f,-.006f,.060f,.059f},{.43f,side*.099f,.001f,.055f,.062f},{.51f,side*.091f,.006f,.068f,.074f},{.64f,side*.082f,0,.083f,.077f},{.77f,side*.075f,-.011f,.086f,.086f},{.885f,side*.074f,-.009f,.085f,.089f}};
        b.loft(leg_rings,22,leg,fabric(pants));
        const Slice shoes[]={{.012f,side*.098f,.038f,.059f,.103f},{.032f,side*.098f,.038f,.059f,.103f},{.068f,side*.098f,.027f,.055f,.091f},{.088f,side*.098f,.003f,.051f,.055f},{.122f,side*.098f,-.002f,.045f,.044f}};
        b.loft(shoes,20,leg,[](V q,float){return q[2]<.04f?V{.32f,.30f,.26f}:V{.038f,.041f,.043f};});
    }
    const float height=(1.74f+.15f*t(5))/1.69f,lateral=1+.16f*t(6),depth=1+.12f*t(6);
    for(auto& v:b.out.vertices) {
        v.position={v.position[0]*lateral,v.position[1]*depth,v.position[2]*height};
        v.normal=normal({v.normal[0]/lateral,v.normal[1]/depth,v.normal[2]/height});
    }
    return std::move(b.out);
}
}
