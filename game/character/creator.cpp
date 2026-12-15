#include "creator.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <numbers>
#include <span>
#include <utility>

namespace omg::character {
namespace {
using V = std::array<float,3>;
using Group = MaterialGroup;
constexpr float pi = std::numbers::pi_v<float>;
struct Tone { const char* name; V color; };
constexpr Tone skins[]{
    {"Warm Ivory",{.63f,.354f,.242f}}, {"Porcelain",{.78f,.49f,.38f}},
    {"Peach",{.67f,.37f,.29f}}, {"Olive",{.46f,.272f,.14f}},
    {"Golden Tan",{.385f,.183f,.091f}}, {"Chestnut",{.26f,.109f,.055f}},
    {"Umber",{.156f,.062f,.035f}}, {"Deep Brown",{.084f,.034f,.021f}}
};
constexpr Tone hairTones[]{
    {"Espresso",{.038f,.019f,.013f}}, {"Black",{.012f,.010f,.012f}},
    {"Chestnut",{.136f,.054f,.024f}}, {"Auburn",{.20f,.055f,.022f}},
    {"Honey Blond",{.42f,.239f,.094f}}, {"Ash Blond",{.48f,.356f,.218f}},
    {"Dark Brown",{.075f,.034f,.022f}}, {"Silver",{.38f,.36f,.34f}}
};
constexpr Tone irises[]{
    {"Dark Brown",{.112f,.049f,.022f}}, {"Amber",{.31f,.145f,.037f}},
    {"Hazel",{.157f,.133f,.053f}}, {"Green",{.085f,.173f,.107f}},
    {"Blue",{.065f,.156f,.25f}}, {"Grey",{.148f,.184f,.201f}}
};
constexpr Tone fabric[]{
    {"Petrol",{.043f,.145f,.17f}}, {"Merlot",{.221f,.051f,.045f}},
    {"Sage",{.146f,.197f,.116f}}, {"Sand",{.55f,.416f,.256f}},
    {"Indigo",{.053f,.074f,.136f}}, {"Graphite",{.058f,.063f,.073f}}
};
constexpr const char* styles[]{"Short Crop","Side Part","Layered Bob","Long Waves","Low Ponytail","Buzz Cut"};
constexpr const char* beards[]{"None","Light Stubble","Short Beard","Full Beard"};
constexpr const char* categories[]{"Face","Features","Hair / Skin","Body / Style"};
struct Control {
    Category tab;
    const char* name;
    int options{};
};
constexpr Control controls[]{
    {Category::face,"Face width"}, {Category::face,"Jawline"}, {Category::face,"Chin"},
    {Category::face,"Cheekbones"}, {Category::face,"Brow ridge"},
    {Category::features,"Eye spacing"}, {Category::features,"Eye shape"},
    {Category::features,"Eye color",std::size(irises)}, {Category::features,"Eyebrows"},
    {Category::features,"Nose bridge"}, {Category::features,"Nose width"},
    {Category::features,"Lip fullness"}, {Category::features,"Mouth width"},
    {Category::hair_skin,"Hairstyle",std::size(styles)}, {Category::hair_skin,"Hair color",std::size(hairTones)},
    {Category::hair_skin,"Facial hair",std::size(beards)}, {Category::hair_skin,"Skin tone",std::size(skins)},
    {Category::body_style,"Height"}, {Category::body_style,"Build"}, {Category::body_style,"Shoulders"},
    {Category::body_style,"Top",std::size(fabric)}, {Category::body_style,"Trousers",std::size(fabric)}
};
static_assert(std::size(controls)==unsigned(Field::count));
static_assert(std::size(categories)==unsigned(Category::count));
constexpr int trouserTone(int value) { return (value+5)%std::size(fabric); }
}
const char* category_label(Category c) noexcept { return categories[unsigned(c)]; }
Category category(Field f) noexcept { return controls[unsigned(f)].tab; }
const char* label(Field f) noexcept { return controls[unsigned(f)].name; }
int minimum(Field f) noexcept { return controls[unsigned(f)].options ? 0 : -10; }
int maximum(Field f) noexcept {
    const int n=controls[unsigned(f)].options;
    return n ? n-1 : 10;
}
std::string value_label(Field f,int value) {
    assert(value>=minimum(f) && value<=maximum(f));
    switch(f){
        case Field::eye_color: return irises[value].name;
        case Field::hair: return styles[value];
        case Field::hair_color: return hairTones[value].name;
        case Field::facial_hair: return beards[value];
        case Field::skin: return skins[value].name;
        case Field::top: return fabric[value].name;
        case Field::trousers: return fabric[trouserTone(value)].name;
        default: return (value>0?"+":"")+std::to_string(value);
    }
}
bool valid(const Profile& p) noexcept {
    for(unsigned i=0;i<p.values.size();++i){
        auto f=static_cast<Field>(i);
        if(p.values[i]<minimum(f) || p.values[i]>maximum(f)) return false;
    }
    return true;
}
void adjust(Profile& p,Field f,int delta) noexcept {
    auto& value=p.values[unsigned(f)];
    const auto sum=static_cast<long long>(value)+delta;
    const auto n=controls[unsigned(f)].options;
    value=n ? int((sum%n+n)%n) : int(std::clamp<long long>(sum,minimum(f),maximum(f)));
}
Profile randomize(std::uint64_t seed) noexcept {
    Profile p;
    for(unsigned i=0;i<p.values.size();++i){
        seed+=0x9e3779b97f4a7c15ULL;
        auto x=seed;
        x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
        x=(x^(x>>27))*0x94d049bb133111ebULL;
        x^=x>>31;
        auto f=static_cast<Field>(i);
        p.values[i]=minimum(f)+int(x%unsigned(maximum(f)-minimum(f)+1));
    }
    return p;
}

namespace {
V add(V a,V b){return {a[0]+b[0],a[1]+b[1],a[2]+b[2]};}
V mul(V a,float s){return {a[0]*s,a[1]*s,a[2]*s};}
V sub(V a,V b){return add(a,mul(b,-1));}
V mix(V a,V b,float t){return add(mul(a,1-t),mul(b,t));}
V cross(V a,V b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
float length(V a){return std::sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]);}
V unit(V a){
    const float n=length(a);
    assert(n>0);
    return mul(a,1/n);
}
float sq(float t){return t*t;}
float smooth(float lo,float hi,float x){
    const float t=std::clamp((x-lo)/(hi-lo),0.f,1.f);
    return t*t*(3-2*t);
}
float hill(float x,float radius){return std::exp(-sq(x/radius));}
struct Sample {
    V point, color;
    float param{};
    std::array<float,2> uv{point[0]+.32f*point[1],point[2]-.19f*point[1]};
};
struct Slice { float z,x,y,w,d; };
V ellipse(Slice s,float a){return {s.x+s.w*std::cos(a),s.y+s.d*std::sin(a),s.z};}

struct Builder {
    Mesh out;
    std::vector<std::pair<unsigned,unsigned>> seams;
    explicit Builder(){
        out.vertices.reserve(25500);
        out.indices.reserve(135000);
    }
    unsigned vertex(Group group,Sample v){
        out.vertices.push_back({v.point,{},v.color,group,v.uv,{1,0,0},v.param});
        return unsigned(out.vertices.size()-1);
    }
    void triangle(unsigned a,unsigned b,unsigned c){
        auto& v=out.vertices;
        const V n=cross(sub(v[b].position,v[a].position),sub(v[c].position,v[a].position));
        if(length(n)<1.e-11f) return;
        out.indices.insert(out.indices.end(),{a,b,c});
        for(auto i:{a,b,c}) v[i].normal=add(v[i].normal,n);
    }
    // Closed rings and open ribbons share the same winding and smooth normals.
    template<class Surface>
    void grid(Group group,unsigned rows,unsigned cols,bool closed,bool reverse,Surface surface,float period=0){
        const auto start=unsigned(out.vertices.size());
        for(unsigned i=0;i<rows;++i) for(unsigned j=0;j<cols;++j)
            vertex(group,surface(i,j));
        if(group==Group::hair){
            // Hair patches run from the tip to the root, including the beard.
            auto& v=out.vertices;
            for(unsigned i=0;i<rows;++i) for(unsigned j=0;j<cols;++j){
                const auto k=start+i*cols+j;
                v[k].tangent=sub(v[i?k-cols:k].position,v[i+1<rows?k+cols:k].position);
            }
        }
        // A cylindrical chart needs two U values at the same spatial edge.
        // Merge normals after caps and any attached patches have contributed.
        const auto seam=unsigned(out.vertices.size());
        if(period>0){
            assert(closed);
            for(unsigned i=0;i<rows;++i){
                const unsigned first=start+i*cols;
                auto copy=out.vertices[first];
                copy.uv[0]+=period;
                out.vertices.push_back(copy);
                seams.emplace_back(first,seam+i);
            }
        }
        for(unsigned i=1;i<rows;++i) for(unsigned j=0;j<(closed?cols:cols-1);++j){
            const auto a=start+(i-1)*cols+j;
            const bool split=period>0 && j+1==cols;
            const unsigned b=split?seam+i-1:start+(i-1)*cols+(j+1)%cols;
            const unsigned d=b+(split?1:cols);
            if(reverse){triangle(a,a+cols,b);triangle(b,a+cols,d);}
            else {triangle(a,b,a+cols);triangle(b,d,a+cols);}
        }
    }
    void cap(unsigned base,unsigned sides,bool reverse){
        V center{},color{};
        for(unsigned i=0;i<sides;++i){
            const auto& v=out.vertices[base+i];
            center=add(center,v.position);
            color=add(color,v.color);
        }
        const auto tip=vertex(out.vertices[base].material,{mul(center,1.f/sides),mul(color,1.f/sides)});
        for(unsigned j=0;j<sides;++j){
            const auto a=base+j,b=base+(j+1)%sides;
            if(reverse) triangle(tip,b,a);
            else triangle(tip,a,b);
        }
    }
    template<class Surface>
    void loft(Group group,std::span<const Slice> rings,unsigned sides,Surface surface,float period=0){
        const auto start=unsigned(out.vertices.size());
        grid(group,unsigned(rings.size()),sides,true,false,[&](unsigned i,unsigned j){
            return surface(rings[i],2*pi*j/sides);
        },period);
        cap(start,sides,true);
        cap(start+unsigned(rings.size()-1)*sides,sides,false);
    }
};
struct Traits {
    const Profile& profile;
    int get(Field f) const {return profile.values[unsigned(f)];}
    float morph(Field f) const {return .1f*get(f);}
    V skin=skins[get(Field::skin)].color;
    V hair=hairTones[get(Field::hair_color)].color;
    float eyeX=.033f+.0048f*morph(Field::eye_spacing);
    float mouth=.0245f+.0055f*morph(Field::mouth_width);
    float nose=.0118f+.0027f*morph(Field::nose_width);
    float jaw=morph(Field::jaw), chin=morph(Field::chin), cheek=morph(Field::cheekbones);
    float ridge=morph(Field::brow_ridge), bridge=morph(Field::nose_bridge);
};
constexpr float eyeZ=1.58f, lipZ=1.507f;

// Horizontal sections from submental plane through the occiput to the vertex.
// Width, anterior and posterior extents are independent of the facial relief.
struct Section { float z,width,front,back; };
Section section(const Traits& t,float z){
    constexpr Section skull[]{
        {1.451f,.012f,.062f,.037f},{1.457f,.028f,.083f,.013f},
        {1.469f,.045f,.095f,-.012f},{1.486f,.056f,.096f,-.041f},
        {1.503f,.062f,.096f,-.058f},{1.528f,.067f,.097f,-.083f},
        {1.554f,.073f,.096f,-.099f},{1.58f,.074f,.095f,-.104f},
        {1.605f,.075f,.098f,-.106f},{1.635f,.079f,.096f,-.103f},
        {1.658f,.077f,.088f,-.098f},{1.68f,.069f,.074f,-.087f},
        {1.698f,.053f,.052f,-.067f},{1.709f,.034f,.031f,-.046f},
        {1.715f,.014f,.006f,-.024f},{1.716f,.004f,-.005f,-.013f}
    };
    unsigned i=1;
    assert(z>=skull[0].z && z<=skull[std::size(skull)-1].z);
    while(z>skull[i].z) ++i;
    const auto& a=skull[i-1];
    const auto& b=skull[i];
    const auto& l=skull[i>1?i-2:0];
    const auto& r=skull[std::min(i+1,unsigned(std::size(skull)-1))];
    const float dz=b.z-a.z,u=(z-a.z)/dz;
    auto cubic=[&](float Section::*v){
        const float left=(b.*v-l.*v)/(b.z-l.z),right=(r.*v-a.*v)/(r.z-a.z);
        return std::lerp(a.*v,b.*v,u*u*(3-2*u))+dz*u*(1-u)*((1-u)*left-u*right);
    };
    const float breadth=1.025f+.04f*smooth(1.47f,1.548f,z)+.032f*hill(z-1.504f,.024f);
    const float width=cubic(&Section::width)*breadth*(1+.09f*t.morph(Field::face_width)
        +.126f*t.jaw*hill(z-1.495f,.034f)+.04f*t.cheek*hill(z-1.554f,.021f));
    return {z,width,cubic(&Section::front)+.007f*t.chin*hill(z-1.471f,.022f),cubic(&Section::back)};
}
float vault(Section s,float c){
    const float flatten=c>0 ? .27f*c*(1-c*c) : 0;
    return std::lerp(s.back,s.front,.5f+.5f*(c+flatten));
}
float browHeight(const Traits& t,float x){
    return 1.600f+.004f*hill(x-t.eyeX-.007f,.014f)-.004f*hill(x-t.eyeX-.022f,.009f);
}
Sample face(const Traits& t,Section s,float angle){
    const float c=std::cos(angle),z=s.z;
    V p{s.width*std::sin(angle),vault(s,c),z};
    const float x=std::abs(p[0]), front=smooth(.02f,.62f,c);
    const float jawShadow=1-smooth(1.448f,1.49f,z);
    V color=mul(t.skin,1-.17f*jawShadow);
    if(c<=0) return {p,color,0,{angle*.077f,z}};

    const float orbit=hill(x-t.eyeX,.021f)*hill(z-eyeZ,.0145f);
    const float arch=hill(x-t.eyeX,.024f)*hill(z-browHeight(t,x),.009f);
    const float cheek=hill(x-.045f,.021f)*hill(z-1.553f,.019f);
    const float trough=hill(z-eyeZ+.014f-.18f*(x-t.eyeX),.0048f)*hill(x-t.eyeX,.018f);
    const float fold=hill(x-t.nose-.005f-.36f*(1.535f-z),.0039f)*hill(z-1.522f,.017f);
    float relief=(.006f+.004f*t.ridge)*arch+.004f*hill(x,.012f)*hill(z-1.60f,.013f)
        -.013f*orbit-.00065f*trough-.00085f*fold+(.007f+.004f*t.cheek)*cheek
        -.003f*hill(x-.051f,.017f)*hill(z-1.518f,.025f)
        -.003f*hill(x-.058f,.016f)*hill(z-1.59f,.021f);
    // Nasion, dorsum, lobule, paired alae, then the recessed nares beside the septum.
    const float wingX=t.nose, nostrilX=.69f*wingX;
    const float tip=hill(x,.84f*wingX)*hill(z-1.543f,.0095f);
    const float alar=hill(x-wingX,.50f*wingX)*hill(z-1.537f,.0064f);
    const float nare=hill(x-nostrilX,.315f*wingX)*hill(z-1.533f-.16f*(x-nostrilX),.00205f);
    const float sulcus=hill(x-1.48f*wingX,.0024f)*hill(z-1.537f,.005f);
    const float bridge=hill(x,wingX*(.64f+.19f*hill(z-1.55f,.019f)))
                      *hill(z-1.557f,.028f)*smooth(1.53f,1.543f,z);
    relief+=(.016f+.006f*t.bridge)*bridge+(.015f+.004f*t.bridge)*tip
           +.012f*alar+.007f*hill(x,.0035f)*hill(z-1.533f,.006f)-.0031f*nare-.0014f*sulcus;
    relief+=.0038f*hill(x,.027f)*hill(z-1.517f,.020f)
           +.00125f*(hill(x-.004f-.12f*(1.527f-z),.0023f)-hill(x,.0028f))*hill(z-1.522f,.008f);

    // Bend the fine rows through the lip seam, with paired peaks in the upper lip.
    const float u=x/t.mouth, v=z-lipZ;
    const float span=1-smooth(.44f,1.10f,u);
    const float cupid=hill(u-.235f,.18f);
    const float upper=hill(v-.0038f,.0033f),lower=hill(v+.0045f,.0041f);
    const float seam=hill(v,.00085f);
    const float fullness=t.morph(Field::lip_fullness);
    const float corner=hill(u-.98f,.17f)*hill(v,.0035f);
    p[2]+=front*(hill(v,.012f)*(.0011f*cupid+.0013f*hill(u-1,.30f)
           +v*(.31f*fullness-.42f*smooth(.42f,1.f,u))*span)
           -.005f*t.chin*hill(z-1.457f,.019f));
    relief+=span*((.0044f+.0018f*fullness)*(upper+.96f*lower)-.0009f*seam)
        -.0021f*corner+.0045f*hill(x,.020f)*hill(z-1.477f,.012f)
        -.002f*hill(x,.019f)*hill(z-1.493f,.005f);
    p[1]+=front*relief;

    const float shade=1-front*((.14f+.15f*smooth(eyeZ-.007f,eyeZ+.004f,z))*orbit+.12f*hill(x-t.eyeX,.022f)*hill(z-1.593f,.005f)
        +.20f*hill(x,.016f)*hill(z-1.531f,.0036f)+.73f*nare+.17f*corner
        +.084f*fold+.044f*trough+.11f*sulcus
        +.19f*hill(x,.018f)*hill(v+.011f,.004f));
    const float warm=front*(.16f*cheek+.18f*tip+.10f*alar);
    color=mix(color,{t.skin[0]*1.1f,t.skin[1]*.53f,t.skin[2]*.64f},warm);
    const V lip{t.skin[0]*.80f+.018f,t.skin[1]*.42f,t.skin[2]*.52f+.008f};
    const float vermilion=front*span*(1-smooth(.0052f,.0082f,std::abs(v)-.0007f*cupid));
    color=mix(color,lip,.80f*vermilion);
    float param=vermilion;
    color=mul(color,shade*(1-.89f*front*seam*span));
    if(t.get(Field::facial_hair)==1){
        const float stubble=smooth(1.509f+.032f*smooth(.026f,.064f,x),1.485f+.032f*smooth(.026f,.064f,x),z);
        const float beard=front*std::max(stubble,hill(v-.014f,.005f)*span);
        color=mix(color,t.hair,.18f*beard);
        param-=beard*(1-vermilion);
    }
    return {p,color,param,{angle*.077f,p[2]}};
}
Sample atFace(const Traits& t,float x,float z){
    const auto s=section(t,z);
    return face(t,s,std::asin(std::clamp(x/s.width,-1.f,1.f)));
}
void head(Builder& b,const Traits& t){
    constexpr float heights[]{
        1.451f,1.457f,1.463f,1.470f,1.477f,1.484f,1.491f,1.495f,1.498f,1.502f,
        1.5058f,1.507f,1.5082f,1.511f,1.514f,1.517f,1.522f,1.527f,1.531f,1.533f,
        1.535f,1.538f,1.542f,1.546f,1.551f,1.557f,1.563f,1.569f,1.575f,1.58f,
        1.585f,1.590f,1.595f,1.60f,1.605f,1.611f,1.62f,1.631f,1.642f,1.654f,
        1.666f,1.678f,1.688f,1.697f,1.704f,1.710f,1.714f,1.716f
    };
    constexpr unsigned sides=112;
    // Retain every anatomical landmark row while resolving the transitions.
    std::array<Section,2*std::size(heights)-1> rings;
    for(unsigned i=0;i<rings.size();++i){
        const auto j=i/2;
        rings[i]=section(t,i%2?.5f*(heights[j]+heights[j+1]):heights[j]);
    }
    const auto start=unsigned(b.out.vertices.size());
    b.grid(Group::skin,rings.size(),sides,true,true,[&](unsigned i,unsigned j){
        // Pack the angular samples around the nose and mouth.
        float u=(float(j)-sides/2)/(sides/2);
        return face(t,rings[i],u*(1.48f+(pi-1.48f)*u*u));
    },2*pi*.077f);
    b.cap(start,sides,false);
    b.cap(start+(rings.size()-1)*sides,sides,true);
}

void eye(Builder& b,const Traits& t,float side){
    constexpr float radius=.0147f;
    const float cx=side*t.eyeX, cy=atFace(t,cx,eyeZ).point[1]+.0012f;
    const float shape=t.morph(Field::eye_shape);
    const V iris=irises[t.get(Field::eye_color)].color;
    // Local eye coordinates keep the limbus circular across triangle edges.
    constexpr float irisRadius=.0058f;
    constexpr unsigned sides=32,rows=15;
    const float upperLid=.61f*irisRadius;
    const auto start=unsigned(b.out.vertices.size());
    b.grid(Group::eyes,rows,sides,true,false,[&](unsigned i,unsigned j){
        float u=float(i)/(rows-1);
        const float theta=.046f+1.04f*u+1.90f*u*u*u;
        const float a=j*2*pi/sides,r=radius*std::sin(theta);
        const float dx=r*std::cos(a),dz=r*std::sin(a);
        return Sample{{cx+dx,cy+radius*std::cos(theta),eyeZ+dz},iris};
    });
    b.cap(start,sides,true);
    b.cap(start+(rows-1)*sides,sides,false);
    for(auto& v:std::span{b.out.vertices}.subspan(start)){
        v.normal=sub(v.position,{cx,cy,eyeZ});
        v.uv={v.normal[0]/irisRadius,v.normal[2]/irisRadius};
        // The transparent cornea has a steeper curvature than the sclera.
        const float cornea=1-smooth(.77f,1.48f,std::hypot(v.uv[0],v.uv[1]));
        v.position[1]+=.00054f*cornea;
        v.normal[0]*=1+.69f*cornea;
        v.normal[2]*=1+.69f*cornea;
        const float u=v.normal[0]/.0134f;
        const float lid=(upperLid+.00125f*shape)*(1-.72f*u*u)+side*u*(.0011f+.00145f*shape);
        v.surface_param=.59f+.41f*smooth(0,.0045f,lid-v.normal[2]);
    }

    constexpr unsigned lidSides=48;
    constexpr float rings[]{0,.00038f,.001f,.0024f,.0045f,.0056f,.007f,.009f,.012f,.016f};
    const auto lidStart=b.out.vertices.size();
    b.grid(Group::skin,std::size(rings),lidSides,true,false,[&](unsigned i,unsigned j){
        const float a=2*pi*j/lidSides, u=std::cos(a),v=std::sin(a),d=rings[i];
        const bool top=v>0;
        const float dx=(.0134f+.62f*d)*u;
        const float aperture=(top?upperLid:.00395f)+.00125f*shape;
        const float dz=v*(aperture*(1-.27f*u*u)+d)+side*u*(.0011f+.00145f*shape);
        auto sample=atFace(t,cx+dx,eyeZ+dz);
        const float globe=cy+std::sqrt(std::max(0.f,sq(radius)-sq(dx)-sq(dz)));
        const float fold=top?-.0011f*hill(d-.0056f,.0011f):0.f;
        const float lid=globe+.00075f+(top?.0015f:.00043f)*hill(d-.003f,.003f);
        const float surface=sample.point[1];
        const float rim=(top?.0017f:.0021f)*(1-smooth(.004f,.014f,d))-.001f*smooth(.012f,.016f,d);
        sample.point[1]=std::max(lid,surface+rim+fold);
        if(i==0) sample.point[1]-=.00042f;
        if(i==std::size(rings)-1) sample.point[1]=surface-.001f;
        const float tear=hill(side*u+1,.15f);
        if(i<2) sample.color=mix(sample.color,{.38f,.083f,.056f},.55f*tear+.19f);
        if(i==1 && top) sample.color=mix(mul(t.hair,.09f),sample.color,.25f*tear);
        else if(i==2 && top) sample.color=mul(sample.color,.52f);
        else if(top && i==5) sample.color=mul(sample.color,.56f);
        else if(!top && i==1) sample.color=mul(sample.color,1.10f);
        return sample;
    });

    // Match the outer lid to the local tangent plane of the surrounding cheek.
    for(unsigned i=3;i<std::size(rings);++i) for(unsigned j=0;j<lidSides;++j){
        auto& v=b.out.vertices[lidStart+i*lidSides+j];
        const float x=v.position[0],z=v.position[2],h=.002f;
        const float blend=z<eyeZ?smooth(.0025f,.009f,rings[i]):smooth(.006f,.009f,rings[i]);
        if(blend==0) continue;
        const V du=sub(atFace(t,x+h,z).point,atFace(t,x-h,z).point);
        const V dv=sub(atFace(t,x,z+h).point,atFace(t,x,z-h).point);
        v.normal=mix(unit(v.normal),unit(cross(dv,du)),blend);
    }
    // Swept upper lashes emerge from the lid margin, thinning at both canthi.
    for(int k=0;k<36;++k){
        const float angle=pi*(.065f+.87f*k/35.f);
        const float u=std::cos(angle), outer=side*u;
        const float rise=(.0011f+.00135f*std::sin(angle))*(1+.19f*std::cos(11*k));
        const float col=angle*lidSides/(2*pi);
        const unsigned left=unsigned(col);
        auto margin=[&](unsigned j){ return b.out.vertices[lidStart+lidSides+j].position; };
        const V root=mix(margin(left),margin(left+1),col-left);
        b.grid(Group::hair,3,2,false,false,[&](unsigned i,unsigned j){
            const float q=1-i*.5f;
            const float x=root[0]+side*(.33f+.27f*outer)*rise*q+(float(j)-.5f)*(.00069f-.00053f*q);
            return Sample{{x,root[1]+rise*q,root[2]+rise*q*q*.48f},
                          mix(mul(t.hair,.38f),t.skin,.17f*q),.2f,{.0006f*j,q}};
        });
    }
    const float thickness=t.morph(Field::eyebrows);
    auto brow=[&](float u,float across){
        const float x=t.eyeX-.020f+.043f*u;
        const float w=(.0035f+.00155f*thickness)*(.15f+.85f*std::sin(pi*(.14f+.85f*u)))*(1-.4f*u);
        const float z=browHeight(t,x)-.0024f+.0026f*thickness*std::sin(pi*u)+across*w;
        auto sample=atFace(t,side*x,z);
        sample.point[1]+=(.0011f-.0008f*across*across)*std::sin(pi*u)+.00048f;
        sample.point[2]+=.00027f*std::sin(87*u)*across;
        sample.point[0]+=side*.0017f*hill(u,.105f)*sq(across);
        const float edge=.56f*sq(sq(across))+.34f*hill(u,.085f);
        sample.color=mix(mul(t.hair,.50f),sample.color,edge);
        sample.uv={across*.004f,u};
        sample.param=.08f;
        return sample;
    };
    b.grid(Group::hair,35,7,false,side<0,[&](unsigned i,unsigned j){
        return brow(1-i/34.f,j/3.f-1);
    });
    for(unsigned k=0;k<56;++k){
        const float u=k/64.f;
        b.grid(Group::hair,3,2,false,side<0,[&](unsigned i,unsigned j){
            const float q=1-i*.5f;
            const float height=-.67f+.25f*std::sin(k*7.7f)+q*(1.45f-.84f*u);
            auto sample=brow(u+q*(.045f+.088f*u),height+.12f*j);
            sample.point[1]+=.00049f;
            sample.color=mul(t.hair,.64f+.16f*std::sin(k*3.6f));
            sample.uv={.00042f*j,q};
            return sample;
        });
    }
}
void ear(Builder& b,const Traits& t,float side){
    const float base=section(t,1.557f).width;
    constexpr float radial[]{.07f,.21f,.36f,.46f,.54f,.62f,.71f,.79f,.86f,.93f,1.f,.94f,.72f};
    constexpr float depth[]{.001f,.002f,.004f,.007f,.009f,.007f,.005f,.009f,.013f,.014f,.010f,.003f,-.008f};
    constexpr unsigned sides=28;
    const auto start=unsigned(b.out.vertices.size());
    b.grid(Group::skin,std::size(radial),sides,true,side>0,[&](unsigned i,unsigned j){
        const float a=2*pi*j/sides, v=radial[i]*std::sin(a),u=radial[i]*std::cos(a);
        const float lobe=hill(v+.82f,.22f);
        const float tragus=hill(u-.48f,.23f)*hill(v+.14f,.18f);
        const float helix=depth[i]+.006f*tragus+.003f*hill(u+.16f,.12f)*hill(v-.44f,.2f);
        const float y=.003f+.016f*u*(1+.18f*v)-.006f*v+.003f*lobe;
        // Curve the bottom of the helix into the cheek with a rounded lobule.
        const float outer=std::lerp(helix,.008f-.003f*sq(u),smooth(-.48f,-.95f,v));
        const float x=base+outer+.005f*v-.005f*u-.0025f-.006f*smooth(-.7f,-1.f,v);
        return Sample{{side*x,y,1.559f+.0295f*v},
                      mul({t.skin[0],.74f*t.skin[1],.77f*t.skin[2]},.43f+.57f*radial[i]),
                      0,{y,.031f*v}};
    });
    b.cap(start,sides,side<0);
    b.cap(start+sides*(std::size(radial)-1),sides,side>0);
}

// The same cranial sections drive the scalp and the raised, swept locks.
float hairline(float a){
    const float c=std::cos(a);
    // Carry a broad sideburn up to the helix, then follow its arc into the nape.
    return 1.583f+.057f*smooth(.17f,.72f,c)-.061f*smooth(-.10f,-.9f,c)
        -.035f*hill(c-.285f,.146f)+.006f*hill(c,.16f)+.009f*hill(c-.705f,.14f)
        +.002f*std::sin(7*a)+.0012f*std::sin(19*a);
}
Sample scalp(const Traits& t,float root,float u,float lift){
    const int style=t.get(Field::hair);
    const float flow=style==1?-.96f:style==4?.02f:.36f;
    const float a=root+flow*std::sin(u*1.49f)*std::cos(root);
    root=std::remainder(root,2*pi);
    const float wave=std::sin(.5f*pi*u);
    const float fringe=smooth(.34f,.93f,std::cos(root));
    const float sweep=style==1?.012f*hill(root+.43f,.59f):style==0?.005f:0.f;
    const float wisps=.00062f*std::sin(47*root)+.00041f*std::cos(31*root);
    const float z=std::lerp(hairline(root)+wisps-fringe*sweep,1.716f,wave);
    const auto s=section(t,z);
    const float c=std::cos(a);
    const float grooves=.04f*std::sin(17*root+3*u)+.037f*std::cos(29*root-2*u);
    const float part=style==1?hill(root-.58f,.085f):0;
    const float volume=style==5?.0046f:style==4?.007f:style==0?.010f:.013f;
    const float depth=volume*(.85f+grooves-.46f*part+.42f*smooth(.3f,1.f,c))
                      *(1.f-.93f*fringe*(1-smooth(-.02f,.34f,u)))+lift;
    const float radial=depth*std::cos(.5f*pi*u);
    const float rise=std::lerp(depth,volume,smooth(.72f,1.f,u))*wave;
    const float shine=.89f+grooves-.45f*part;
    return {{(s.width+radial)*std::sin(a),vault(s,c)+radial*c,z+rise},mul(t.hair,shine),
            .5f+.42f*std::sin(7*root),{root*.083f,1-u}};
}
void hairstyle(Builder& b,const Traits& t){
    const int style=t.get(Field::hair);
    const auto start=unsigned(b.out.vertices.size());
    constexpr unsigned cols=108, rows=19;
    b.grid(Group::hair,rows,cols,true,true,[&](unsigned i,unsigned j){
        const float u=float(i)/(rows-1);
        const float a=2*pi*j/cols;
        auto strand=scalp(t,a,u,0);
        if(i==0){
            const auto root=face(t,section(t,strand.point[2]),a);
            const float rear=1-smooth(-.25f,.4f,std::cos(a));
            strand.point=mix(root.point,strand.point,.07f+.93f*rear);
            strand.point[1]-=.0015f*rear;
            strand.color=mix(strand.color,t.skin,.27f*smooth(.25f,.80f,std::cos(a)));
        }
        strand.uv[0]=a*.083f;
        return strand;
    },2*pi*.083f);
    b.cap(start+(rows-1)*cols,cols,true);
    // Roll the lower edge back under the occiput.
    const auto edge=unsigned(b.out.vertices.size());
    const unsigned first=cols/6,last=cols-first;
    for(unsigned j=first;j<=last;++j){
        const auto& root=b.out.vertices[start+j];
        auto p=root.position;
        const float temple=smooth(-.25f,.12f,std::cos(2*pi*j/cols));
        p[0]*=.94f-.045f*temple;
        p[1]*=.86f;
        p[2]-=.003f+.002f*temple;
        const auto base=b.vertex(Group::hair,{p,mul(root.color,.62f),root.surface_param,root.uv});
        b.out.vertices[base].tangent=b.out.vertices[start+j].tangent;
        if(j>first){
            const unsigned a=edge+j-first,bottom=start+j;
            b.triangle(a-1,bottom-1,a);
            b.triangle(a,bottom-1,bottom);
        }
    }
    if(style==5) return;
    // Two staggered layers of narrow ribbons. Each follows a streamline
    // of the scalp, with independent tip length and a rounded cross-section.
    for(int k=0;k<88;++k){
        const float seed=k*2.399963f;
        const float root=(k-43.5f)*.031f+.008f*std::sin(seed);
        const float fringe=smooth(.36f,.90f,std::cos(root));
        const float length=.43f+.18f*std::cos(seed)+.15f*fringe;
        const float offset=k%2?.10f+.06f*std::sin(seed):0.f;
        b.grid(Group::hair,9,3,false,true,[&](unsigned i,unsigned j){
            const float v=i/8.f, arch=std::sin(pi*v);
            const float u=offset+length*v;
            const float across=float(j)-1.f;
            const float halfWidth=.002f+.026f*std::sqrt(std::max(0.f,arch));
            const float a=root+across*halfWidth+.013f*std::sin(5*v+seed);
            auto lock=scalp(t,a,u,(.00080f-.00049f*sq(across))*arch-.00055f*sq(v));
            if(i==0 && k%2==0){
                const auto skin=face(t,section(t,lock.point[2]),a);
                lock.point=mix(lock.point,skin.point,.17f*fringe);
                lock.point[2]-=.00165f*fringe*(1+.7f*std::cos(seed));
                lock.color=mix(lock.color,t.skin,.21f*fringe);
            }
            lock.color=mul(lock.color,.98f+.14f*std::sin(seed)-.11f*sq(across));
            lock.uv={root*.083f+across*.0018f,1-u};
            return lock;
        });
    }
    if(style==2 || style==3){
        const bool longHair=style==3;
        b.grid(Group::hair,15,60,false,true,[&](unsigned i,unsigned j){
            const float u=i/14.f,a=1.03f+(2*pi-2.06f)*j/59;
            const float waves=std::sin(11*a+u*3)+.4f*std::cos(17*a-4*u);
            auto root=scalp(t,a,.34f,0);
            const float end=(longHair?1.277f:1.472f)+.017f*waves;
            const float flare=.01f*waves+.012f*std::sin(12*u+2*a);
            const float w=(longHair?.136f:.087f)+flare;
            const V tip{w*std::sin(a),(.118f+flare)*std::cos(a)-.017f,end};
            auto p=mix(tip,root.point,u);
            const float behindEar=hill(p[2]-1.56f,.038f)*hill(std::cos(a),.38f);
            p[0]+=((longHair?-.012f:.012f)*std::sin(pi*u)+.014f*behindEar)*std::sin(a);
            p[1]-=.015f*std::sin(pi*u);
            return Sample{p,mul(t.hair,.86f+.12f*waves),.5f,{a*.10f,1-.76f*u}};
        });
    } else if(style==4){
        const Slice tail[]{
            {1.277f,.026f,-.137f,.008f,.008f},{1.326f,.013f,-.136f,.031f,.026f},
            {1.409f,-.012f,-.13f,.035f,.031f},{1.48f,0,-.113f,.028f,.026f},
            {1.519f,0,-.099f,.018f,.019f},{1.56f,0,-.074f,.033f,.026f}
        };
        b.loft(Group::hair,tail,24,[&](Slice s,float a){
            return Sample{ellipse(s,a),mul(t.hair,.84f+.24f*std::cos(5*a+22*s.z)),.5f,{a*.032f,(1.56f-s.z)/.283f}};
        },2*pi*.032f);
        const Slice tie[]{{1.507f,0,-.104f,.024f,.024f},{1.522f,0,-.097f,.023f,.024f}};
        b.loft(Group::cloth,tie,10,[](Slice s,float a){return Sample{ellipse(s,a),{.026f,.026f,.03f}};});
    }
}
void beard(Builder& b,const Traits& t){
    const int style=t.get(Field::facial_hair);
    if(style<2) return;
    const bool full=style==3;
    b.grid(Group::hair,11,49,false,true,[&](unsigned i,unsigned j){
        const float u=i==0?0.f:(i-1)/9.f,a=(float(j)-24)*.058f;
        const float fringe=std::cos(27*a+u*2);
        const float top=1.491f+.041f*smooth(.26f,.97f,std::abs(a))
                        +.042f*smooth(1.05f,1.42f,std::abs(a))+.005f*hill(a,.16f);
        const float z=std::lerp(1.454f+.042f*sq(std::sin(a)),top,u);
        auto v=face(t,section(t,z),a);
        const float coat=(full?.014f:.006f)*(.86f+.14f*fringe)*std::sin(pi*u);
        v.point[0]+=(coat+.002f)*std::sin(a);
        v.point[1]+=(coat+.002f)*std::cos(a);
        v.point[2]-=(full?.026f:.006f)*(1-u)*(.92f+.08f*fringe);
        if(i==0){
            v.point[0]*=.68f;
            v.point[1]*=.38f;
            v.point[2]+=(full?.022f:.008f)*std::cos(a);
        }
        const float sideburn=smooth(1.17f,1.395f,std::abs(a));
        v.point[0]*=1-.09f*sideburn;
        v.point[2]+=(full?.012f:.003f)*sideburn*(1-u);
        v.color=mul(t.hair,.78f+.16f*fringe+.09f*u);
        v.uv={.07f*a,1-u};
        v.param=.5f;
        return v;
    });
    for(float side:{-1.f,1.f}){
        b.grid(Group::hair,4,11,false,side>0,[&](unsigned i,unsigned j){
            const float u=j/10.f,v=i/3.f,x=.0001f+u*t.mouth*1.20f;
            const float z=1.515f+.010f*v-.014f*u*u+.001f*std::sin(5*u);
            auto sample=atFace(t,side*x,z);
            sample.point[1]+=.0013f+(full?.004f:.002f)*std::sin(pi*v);
            sample.color=mul(t.hair,.75f+.18f*std::sin(28*u+v));
            sample.uv={side*x,1-v};
            sample.param=.08f;
            return sample;
        });
    }
}

V pivot(V p,float z,float a){
    const float h=p[2]-z,y=p[1];
    return {p[0],std::cos(a)*y-std::sin(a)*h,z+std::sin(a)*y+std::cos(a)*h};
}
struct Body {
    const Traits& t;
    Pose pose;
    float build=t.morph(Field::build);
    float shoulder=t.morph(Field::shoulders);
    float stride=std::sin(pose.gait_phase)*std::clamp(pose.gait_weight,0.f,1.f);
    float span=.174f+.016f*build+.022f*shoulder;
    V shirt=fabric[t.get(Field::top)].color;
    V pants=mul(fabric[trouserTone(t.get(Field::trousers))].color,.68f);

    V torso(V p) const {
        const float upper=smooth(1.12f,1.32f,p[2])*(1-smooth(1.36f,1.42f,p[2]));
        p[0]*=1+.155f*build+.135f*shoulder*upper;
        p[1]*=1+.21f*build;
        return p;
    }
};
float drape(float a,float z){
    return .96f+.038f*std::sin(7*a+z*12)+.026f*std::cos(4*a+z*61);
}
using Armhole=std::array<unsigned,16>;
struct Shirt { Armhole left, right; };
Shirt trunk(Builder& b,const Body& body){
    const Slice tee[]{
        {.921f,0,-.005f,.143f,.096f},{.955f,0,-.004f,.149f,.104f},
        {1.005f,0,-.003f,.139f,.096f},{1.068f,0,0,.132f,.090f},
        {1.146f,0,0,.144f,.096f},{1.226f,0,.004f,.165f,.110f},
        {1.287f,0,.003f,.178f,.113f},{1.334f,0,.002f,.196f,.098f},
        {1.379f,0,0,.149f,.082f},{1.403f,0,0,.108f,.074f},
        {1.420f,0,0,.076f,.064f}
    };
    auto collar=[&](Slice s,float a){
        auto p=body.torso(ellipse(s,a));
        const float front=std::max(0.f,std::sin(a));
        p[2]-=.035f*sq(front)*smooth(1.33f,1.422f,s.z);
        const float chest=hill(s.z-1.262f,.068f)*front;
        p[1]+=chest*(.008f*hill(std::abs(p[0])-.078f,.051f)-.004f*hill(p[0],.025f))
             +.003f*std::cos(a*6)*hill(s.z-.97f,.052f);
        const float inset=smooth(1.355f,1.413f,s.z);
        p[0]=std::lerp(p[0],s.w*std::cos(a)*(1+.09f*body.build),inset);
        p[1]=std::lerp(p[1],s.d*std::sin(a)*(1+.08f*body.build),inset);
        return p;
    };
    // Leave two four-by-four openings. The sleeve and the torso share
    // the entire perimeter, including the normals along the shoulder slope.
    constexpr unsigned cols=22, underarm=5, shoulder=9;
    unsigned shirt[std::size(tee)][cols];
    for(unsigned i=0;i<std::size(tee);++i){
        const auto s=tee[i];
        for(unsigned j=0;j<cols;++j){
            const unsigned column=j%(cols/2);
            if(i>underarm && i<shoulder && (column<2 || column>9)) continue;
            const float a=2*pi*j/cols;
            auto p=collar(s,a);
            if(i==underarm) p[0]*=1-.11f*sq(std::cos(a));
            shirt[i][j]=b.vertex(Group::cloth,{p,mul(body.shirt,drape(a,s.z))});
        }
    }
    auto opening=[&](int center,int direction){
        // Start at the top and trace the front, armpit and back in order.
        auto seam=[&](unsigned row,int offset){
            return shirt[row][(cols+center+direction*offset)%cols];
        };
        Armhole rim{
            seam(9,0),seam(9,1),seam(9,2),seam(8,2),
            seam(7,2),seam(6,2),seam(5,2),seam(5,1),
            seam(5,0),seam(5,-1),seam(5,-2),seam(6,-2),
            seam(7,-2),seam(8,-2),seam(9,-2),seam(9,-1)
        };
        // Round the rectangular grid boundary into the armhole before
        // accumulating the face normals on either side of the seam.
        for(unsigned j=0;j<rim.size();++j){
            const float a=2*pi*j/rim.size(),c=std::cos(a);
            const float x=.128f-.020f*c+.009f*(1-c*c);
            auto& p=b.out.vertices[rim[j]].position;
            const V oval{direction*x*(1+.14f*body.build+.11f*body.shoulder),
                         .076f*(1+.19f*body.build)*std::sin(a),1.312f+.091f*c};
            p=mix(p,oval,.87f);
        }
        return rim;
    };
    const Shirt result{opening(cols/2,-1),opening(0,1)};
    for(unsigned i=1;i<std::size(tee);++i) for(unsigned j=0;j<cols;++j){
        const unsigned column=j%(cols/2);
        if(i>underarm && i<=shoulder && (column<2 || column>=9)) continue;
        const unsigned k=(j+1)%cols;
        b.triangle(shirt[i-1][j],shirt[i-1][k],shirt[i][j]);
        b.triangle(shirt[i-1][k],shirt[i][k],shirt[i][j]);
    }
    // Folded chest pocket follows the same shirt sections as the chest.
    b.grid(Group::cloth,6,9,false,false,[&](unsigned i,unsigned j){
        constexpr float levels[]{0,.035f,.86f,.89f,.97f,1};
        const float u=j/8.f,v=levels[i];
        const float h=1.189f+.112f*v+.018f*(1-v)*std::abs(2*u-1);
        const unsigned row=h<tee[5].z?4:h<tee[6].z?5:6;
        const auto& lo=tee[row];
        const auto& hi=tee[row+1];
        const float a=1.73f+.57f*u;
        auto p=mix(collar(lo,a),collar(hi,a),(h-lo.z)/(hi.z-lo.z));
        p[1]+=.002f+.003f*std::sin(pi*u)+.002f*v;
        const float hem=(j==0 || j==8 || i==0 || i==2)?.71f:i==4?1.16f:.97f;
        return Sample{p,mul(body.shirt,hem)};
    });
    const Slice rib[]{
        {1.406f,0,0,.106f,.076f},{1.420f,0,0,.081f,.067f},{1.423f,0,0,.073f,.061f},
        {1.413f,0,0,.068f,.056f}
    };
    b.grid(Group::cloth,std::size(rib),132,true,false,[&](unsigned i,unsigned j){
        const float a=2*pi*j/132;
        auto p=collar(rib[i],a);
        const float ridge=std::cos(66*a);
        p[2]+=.00037f*ridge;
        return Sample{p,mul(body.shirt,(i==1?.95f:.61f)+.104f*ridge),0,{a*.078f,i*.005f}};
    },2*pi*.078f);
    const Slice neck[]{
        rib[3],{1.430f,0,0,.060f,.054f},{1.446f,0,.002f,.055f,.053f},
        {1.469f,0,.003f,.053f,.054f},{1.51f,0,.004f,.054f,.055f}
    };
    b.grid(Group::skin,std::size(neck),132,true,false,[&](unsigned i,unsigned j){
        const auto s=neck[i];
        const float a=2*pi*j/132;
        auto p=collar(s,a);
        if(i==0) p[2]+=.00037f*std::cos(66*a);
        const float tendon=hill(std::abs(std::cos(a))-(.33f+5.f*(s.z-1.39f)),.18f);
        if(i>0){
            p[1]+=s.y+.004f*tendon*std::max(0.f,std::sin(a));
            p[2]=s.z-(i==1?.013f:0.f)*sq(std::max(0.f,std::sin(a)));
        }
        const float notch=hill(p[0],.012f)*hill(p[2]-1.403f,.014f)*std::max(0.f,std::sin(a));
        const float clavicle=hill(std::abs(p[0])-.034f,.018f)*hill(p[2]-1.402f,.012f);
        if(i>0) p[1]+=.003f*clavicle-.004f*notch;
        return Sample{p,mul(body.t.skin,.86f+.10f*tendon-.10f*smooth(1.421f,1.48f,s.z)-.14f*notch)};
    });
    const Slice belt[]{{.909f,0,-.006f,.156f,.108f},{.937f,0,-.005f,.151f,.105f},
                        {.942f,0,-.005f,.146f,.102f}};
    b.loft(Group::leather,belt,20,[&](Slice s,float a){
        return Sample{body.torso(ellipse(s,a)),std::sin(a)>.99f?V{.27f,.22f,.16f}:V{.042f,.021f,.013f}};
    });
    return result;
}
void arm(Builder& b,const Body& body,float side,const Armhole& rim){
    const float swing=body.pose.seated?.40f:-side*body.stride*.32f-.055f;
    const float elbow=body.pose.seated?.92f:.20f+.17f*std::max(0.f,-side*body.stride);
    const float radius=1+.15f*body.build;
    const float reach=body.span+.063f;
    auto joint=[&](V p){
        const float bend=smooth(1.073f,.995f,p[2]);
        return pivot(pivot(p,1.035f,elbow*bend),1.33f,swing);
    };
    const Slice sleeve[]{
        {1.114f,.043f,0,.057f,.057f},{1.121f,.042f,0,.059f,.060f},
        {1.131f,.041f,0,.057f,.058f},{1.19f,.032f,0,.061f,.066f}
    };
    constexpr unsigned sides=16, rows=10;
    const auto base=unsigned(b.out.vertices.size());
    b.grid(Group::cloth,rows,sides,true,side<0,[&](unsigned i,unsigned j){
        const auto s=sleeve[std::min(i,3u)];
        const float a=2*pi*j/sides,c=std::cos(a);
        const auto restPoint=ellipse({s.z-.012f*c,side*(body.span+s.x),s.y,side*s.w*radius,s.d*radius},a);
        auto p=joint(restPoint);
        // Leave room for the inside of the sleeve to flex below the armpit.
        const float inner=std::max(0.f,-c);
        if(i>=3) p[2]-=.021f*sq(inner);
        if(i>=4){
            // Round the deltoid into the fixed neckline while the cuff swings.
            const float u=(i-3)/7.f;
            const auto anchor=b.out.vertices[rim[j]].position;
            const V control{side*(body.span+.041f+.061f*radius*c+.002f*inner),
                            .098f*radius*std::sin(a),1.304f+.080f*c-.019f*inner};
            p=mix(mix(p,control,u),mix(control,anchor,u),u);
        }
        const float hem=s.z<1.13f?.68f:1.f;
        auto uv=std::array{restPoint[0]+.32f*restPoint[1],restPoint[2]-.19f*restPoint[1]};
        if(i>=4){
            const auto& anchor=b.out.vertices[rim[j]];
            for(unsigned k=0;k<2;++k) uv[k]=std::lerp(uv[k],anchor.uv[k],(i-3)/7.f);
        }
        return Sample{p,mul(body.shirt,drape(a,s.z)*hem),0,uv};
    });
    b.cap(base,sides,side>0);
    const auto top=base+(rows-1)*sides;
    for(unsigned j=0;j<sides;++j){
        const unsigned k=(j+1)%sides;
        if(side>0){b.triangle(top+j,top+k,rim[j]);b.triangle(top+k,rim[k],rim[j]);}
        else {b.triangle(top+j,rim[j],top+k);b.triangle(top+k,rim[j],rim[k]);}
    }
    // Turn the palm and thumb toward the thigh gradually from the wrist.
    const float rest=body.pose.seated?0.f:1.f-.65f*std::abs(body.stride);
    auto wrist=[&](V p){
        const float turn=.24f*rest*smooth(.85f,.728f,p[2]);
        const float x=side*p[0]-reach,y=p[1];
        p[0]=side*(reach+std::cos(turn)*x-std::sin(turn)*y-.009f*rest*smooth(.84f,.69f,p[2]));
        p[1]=std::sin(turn)*x+std::cos(turn)*y;
        return joint(p);
    };
    const Slice armRings[]{
        {.698f,-.005f,.004f,.014f,.032f},{.716f,-.002f,.005f,.019f,.041f},
        {.749f,0,.004f,.022f,.043f},{.775f,.001f,0,.021f,.034f},
        {.795f,.001f,0,.022f,.028f},{.82f,0,0,.023f,.029f},
        {.887f,-.002f,-.003f,.031f,.035f},{.966f,-.004f,.002f,.041f,.044f},
        {1.01f,-.006f,0,.039f,.041f},{1.035f,-.009f,-.004f,.036f,.043f},
        {1.07f,-.013f,0,.041f,.045f},{1.14f,-.023f,.002f,.046f,.051f},
        {1.185f,-.028f,0,.046f,.05f}
    };
    b.loft(Group::skin,armRings,18,[&](Slice s,float a){
        const float taper=std::lerp(1.f,radius,smooth(.76f,.90f,s.z));
        auto p=ellipse({s.z,side*(reach+s.x),s.y,s.w*taper,s.d*taper},a);
        const float knuckle=hill(s.z-.709f,.015f)*std::max(0.f,side*std::cos(a));
        p[0]+=side*.0025f*knuckle*std::cos(318.f*(p[1]-.005f));
        return Sample{wrist(p),mul(body.t.skin,1-.21f*smooth(1.087f,1.12f,s.z)),0,{a*.035f,s.z}};
    },2*pi*.035f);
    auto hand=[&](Slice s,float a){
        return Sample{wrist(ellipse({s.z,side*(reach+s.x),s.y,s.w,s.d},a)),mul(body.t.skin,.975f),0,{a*.008f,s.z}};
    };
    auto nail=[&](const Slice& tip,const Slice& jointRing){
        b.grid(Group::skin,4,5,false,side<0,[&](unsigned i,unsigned j){
            const float u=i/3.f,v=j*.5f-1;
            const float x=tip.x+tip.w+.00055f+.003f*u-.00145f*v*v;
            const float y=tip.y+tip.d*.63f*v*(.71f+.29f*std::sin(pi*u));
            const float z=std::lerp(tip.z,jointRing.z,.45f*u);
            return Sample{wrist({side*(reach+x),y,z}),mix(body.t.skin,{.68f,.42f,.38f},i==0?.48f:.21f)};
        });
    };
    constexpr float lengths[]{.061f,.074f,.082f,.075f};
    for(int k=0;k<4;++k){
        const float y=(k-1.5f)*.019f+.005f,h=lengths[k];
        const float curl=rest*(.015f-.0025f*k);
        const Slice digit[]{
            {.705f-h+.6f*curl,-.028f-curl,y,.004f,.004f},
            {.711f-h+.4f*curl,-.026f-.7f*curl,y,.007f,.007f},
            {.705f-.56f*h,-.014f-.16f*curl,y,.0085f,.008f},{.699f,-.004f,y,.009f,.009f},
            {.716f,-.002f,y,.009f,.010f}
        };
        b.loft(Group::skin,digit,8,hand,2*pi*.008f);
        nail(digit[1],digit[2]);
    }
    const Slice thumb[]{
        {.684f,-.029f,.054f,.005f,.005f},{.69f,-.026f,.056f,.01f,.009f},
        {.713f,-.015f,.054f,.012f,.011f},{.743f,-.009f,.038f,.015f,.017f},
        {.756f,0,.025f,.012f,.014f}
    };
    b.loft(Group::skin,thumb,8,hand,2*pi*.008f);
    nail(thumb[1],thumb[2]);
}

// The bottom ring splits into two half-waists. Both inseams share the
// same three vertices, so hip flexion cannot pull the crotch apart.
struct Hips {
    unsigned waist, inseam;
    unsigned rim(float side,unsigned j) const {
        if(j>10) return inseam+j-11;
        return waist+(side>0?15+j:15-j)%20;
    }
};
Hips trousers(Builder& b,const Body& body){
    const Slice pelvis[]{
        {.832f,0,-.014f,.159f,.111f},{.875f,0,-.01f,.159f,.109f},
        {.901f,0,-.008f,.154f,.105f},{.943f,0,-.005f,.143f,.097f}
    };
    const auto waist=unsigned(b.out.vertices.size());
    b.grid(Group::cloth,std::size(pelvis),20,true,false,[&](unsigned i,unsigned j){
        const float a=2*pi*j/20;
        auto p=body.torso(ellipse(pelvis[i],a));
        if(body.pose.seated){
            p[2]+=p[1]*.61f*(1-i/3.f);
            p[1]+=.032f*(1-i/3.f);
        }
        return Sample{p,mul(body.pants,drape(a,p[2]))};
    });
    const auto inseam=unsigned(b.out.vertices.size());
    for(float v:{1.f,0.f,-1.f}){
        auto p=body.torso({0,.065f*v-.012f,.777f+.015f*v*v});
        if(body.pose.seated) p=pivot(p,.87f,1.04f);
        b.vertex(Group::cloth,{p,mul(body.pants,.71f)});
    }
    return {waist,inseam};
}
void leg(Builder& b,const Body& body,Hips hips,float side){
    const float stride=side*body.stride;
    const float hip=body.pose.seated?1.95f:.36f*stride;
    const float knee=body.pose.seated?-1.07f:-.52f*std::max(0.f,-stride);
    const float ankle=-hip-knee+(body.pose.seated?0.f:.14f*stride);
    auto joint=[&](V p){
        const float h=p[2];
        p=pivot(p,.115f,ankle*smooth(.17f,.113f,h));
        p=pivot(p,.454f,knee*smooth(.536f,.371f,h));
        return pivot(p,.87f,hip*smooth(.93f,.81f,h));
    };
    const Slice trouser[]{
        {.087f,.099f,0,.040f,.044f},{.108f,.098f,0,.042f,.046f},
        {.134f,.098f,0,.049f,.052f},{.238f,.098f,-.005f,.054f,.063f},
        {.326f,.097f,-.012f,.062f,.072f},{.398f,.095f,-.003f,.056f,.061f},
        {.453f,.092f,.007f,.056f,.063f},{.501f,.09f,.007f,.064f,.070f},
        {.623f,.085f,.008f,.075f,.084f},{.714f,.081f,.001f,.078f,.093f},
        {.762f,.080f,-.006f,.079f,.098f}
    };
    const auto base=unsigned(b.out.vertices.size());
    b.grid(Group::cloth,std::size(trouser),14,true,side<0,[&](unsigned i,unsigned j){
        const auto s=trouser[i];
        const float a=(float(j)-5)*2*pi/14;
        const float upper=smooth(.52f,.86f,s.z), girth=body.build*smooth(.125f,.32f,s.z);
        auto p=ellipse({s.z,side*s.x*(1+.15f*upper*body.build),s.y,
                         side*s.w*(1+.15f*girth),s.d*(1+.17f*girth)},a);
        const float seam=hill(std::sin(a),.1f);
        p[1]+=.004f*std::sin(5*a+s.z*17)*hill(s.z-.46f,.063f);
        return Sample{joint(p),mul(body.pants,drape(a,s.z)-.14f*seam-.16f*hill(s.z-.10f,.018f)),
                      0,{p[0]+.32f*p[1],s.z}};
    });
    const auto top=base+14*(std::size(trouser)-1);
    for(unsigned j=0;j<14;++j){
        const auto k=(j+1)%14;
        const auto a=hips.rim(side,j),c=hips.rim(side,k);
        if(side>0){ b.triangle(top+j,top+k,a); b.triangle(top+k,c,a); }
        else { b.triangle(top+j,a,top+k); b.triangle(top+k,a,c); }
    }
    // Separate welt, toe box and instep heights, with a raised heel collar.
    const Slice shoe[]{
        {0,0,.049f,.054f,.127f},{.009f,0,.049f,.058f,.131f},
        {.029f,0,.049f,.059f,.132f},{.034f,0,.049f,.056f,.131f},
        {.056f,0,.046f,.055f,.126f},{.070f,0,.037f,.053f,.11f},
        {.091f,0,.008f,.052f,.079f},{.11f,0,-.004f,.052f,.063f},
        {.122f,0,-.006f,.054f,.062f},{.125f,0,-.006f,.047f,.056f}
    };
    b.loft(Group::leather,shoe,26,[&](Slice s,float a){
        const float u=std::sin(a);
        auto p=ellipse(s,a);
        p[0]=side*.099f+p[0]*(1+.15f*u)+side*.072f*p[1];
        const bool tongue=u>.82f && s.z>.069f;
        if(tongue) p[2]+=.012f;
        V color{.033f,.041f,.052f};
        if(s.z<.009f) color={.026f,.027f,.03f};
        else if(s.z<=.029f) color={.50f,.47f,.405f};
        else if(u>.72f && s.z<.07f) color={.079f,.095f,.11f};
        else if(s.z>.117f || tongue) color={.119f,.122f,.12f};
        return Sample{joint(p),color,0,{p[0]+.25f*p[1],p[2]+.42f*p[1]}};
    });
    // Follow the instep from the tongue to the toe box with stitched
    // eyestays and raised flat laces.
    auto instep=[&](float x,float v,float lift,V color){
        const float y=.056f+.086f*v;
        const float z=.123f-.041f*v-.010f*sq(x/.03f)+lift;
        return Sample{joint({side*(.099f+.072f*y)+x,y,z}),color,0,{x,y}};
    };
    for(float edge:{-1.f,1.f}){
        b.grid(Group::leather,9,3,false,edge<0,[&](unsigned i,unsigned j){
            return instep(edge*(.017f+.008f*j),i/8.f,j==1?.002f:0.f,{.105f,.109f,.112f});
        });
    }
    for(int k=0;k<5;++k){
        b.grid(Group::leather,3,7,false,false,[&](unsigned i,unsigned j){
            const float u=j/6.f;
            const float v=.07f+.20f*k+.03f*i+(k%2?.07f:-.07f)*(u-.5f);
            return instep((u-.5f)*.05f,v,.003f+.002f*std::sin(pi*u),{.36f,.34f,.31f});
        });
    }
}
}

Mesh mesh(const Profile& input,Pose pose){
    assert(valid(input));
    assert(std::isfinite(pose.gait_phase) && std::isfinite(pose.gait_weight));
    Builder b;
    const Traits t{input};
    const Body body{t,pose};
    head(b,t);
    for(float side:{-1.f,1.f}){
        eye(b,t,side);
        ear(b,t,side);
    }
    hairstyle(b,t);
    beard(b,t);
    const auto headEnd=b.out.vertices.size();
    const auto shirt=trunk(b,body);
    const auto hips=trousers(b,body);
    for(float side:{-1.f,1.f}){
        arm(b,body,side,side<0?shirt.left:shirt.right);
        leg(b,body,hips,side);
    }
    for(const auto& [a,c]:b.seams){
        auto& v=b.out.vertices;
        const auto n=add(v[a].normal,v[c].normal);
        v[a].normal=v[c].normal=n;
    }
    // Change stature below the jaw without stretching the face or corneas.
    const float rise=.14f*t.morph(Field::height);
    const float scale=1+rise/1.45f;
    // The pelvis drops with the planted foot as the legs swing away from vertical.
    float ground=0;
    if(!pose.seated && body.stride!=0){
        const auto sole=std::ranges::min_element(b.out.vertices,{},[](const Vertex& v){return v.position[2];});
        ground=sole->position[2]*scale;
    }
    for(std::size_t i=0;i<b.out.vertices.size();++i){
        auto& v=b.out.vertices[i];
        if(i<headEnd) v.position[2]+=rise;
        else {
            v.position[2]*=scale;
            v.normal[2]/=scale;
        }
        v.position[2]-=ground;
        v.normal=unit(v.normal);
        if(v.material==Group::hair){
            v.tangent=unit(cross(v.normal,cross(v.tangent,v.normal)));
        } else {
            const V axis=std::abs(v.normal[2])>.94f?V{0,1,0}:V{0,0,1};
            v.tangent=unit(cross(v.normal,axis));
        }
    }
    return std::move(b.out);
}
}
