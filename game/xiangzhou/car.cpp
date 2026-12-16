#include "game/xiangzhou/presentation.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace omg::xiangzhou {
namespace {
using V = glm::vec3;
using UV = glm::vec2;
constexpr V X{1,0,0}, Y{0,1,0}, Z{0,0,1};
constexpr float pi = std::numbers::pi_v<float>;
enum Finish { Paint, Window, Black, Rubber, Alloy, Lens, Red, White, Amber, Count };

float square(float x) { return x*x; }
float bell(float t) { return std::exp(-t*t); }

// Polar tread chart. Four longitudinal channels and alternating oblique
// sipes meet a smooth shoulder. Relief and roughness use the same tread mask.
Material tyre() {
    constexpr unsigned n=512;
    auto make=[](bool srgb) {
        return std::make_shared<TextureImage>(512,512,srgb,false,std::vector<uint8_t>(512*512*4,255));
    };
    auto albedo=make(true), normal=make(false), orm=make(false);
    auto relief=[](float u,float v) {
        const float d=std::abs(v-.5f);
        const float band=std::abs(std::remainder(d+.08f,.16f));
        const float cut=std::abs(std::remainder(u*48.f + 3.f*d,1.f));
        const float block=glm::smoothstep(.009f,.021f,band)*glm::smoothstep(.03f,.15f,cut);
        return (1.f-glm::smoothstep(.31f,.36f,d))*(block-1.f);
    };
    constexpr float step=1.f/n;
    for (unsigned j=0;j<n;++j) for (unsigned i=0;i<n;++i) {
        const float u=i*step,v=j*step, h=relief(u,v);
        V slope=glm::normalize(V{relief(u-step,v)-relief(u+step,v),
                                 4*(relief(u,v-step)-relief(u,v+step)),1.35f});
        const unsigned k=4*(j*n+i);
        const unsigned grain=((k*2654435761u) >> 27);
        for(unsigned c=0;c<3;++c) {
            albedo->rgba[k+c]=uint8_t(36+14*h+grain*.24f+c);
            normal->rgba[k+c]=uint8_t((1+slope[c])*127.5f);
        }
        orm->rgba[k]=uint8_t(246+100*h);
        orm->rgba[k+1]=uint8_t(184-23*h+grain);
        orm->rgba[k+2]=0;
    }
    Material m;
    m.albedoMap=albedo;
    m.normalMap=normal;
    m.ormMap=orm;
    m.normalScale=m.albedoWeight=m.roughness=1.f;
    return m;
}

Material finish(Finish f,bool trail) {
    Material m;
    switch(f) {
    case Paint:
        m.baseColor=trail ? V(.21f,.18f,.124f) : V(.044f,.088f,.166f);
        m.metallic=.57f;
        m.roughness=.215f;
        break;
    case Window:
        m.baseColor=V(.009f,.019f,.028f);
        m.metallic=.14f;
        m.roughness=.16f;
        break;
    case Black: m.roughness=.69f; break;
    case Rubber: {
        static const Material tread=tyre();
        return tread;
    }
    case Alloy: m.metallic=.91f; m.roughness=.275f; break;
    case Lens: m.roughness=.17f; m.metallic=.22f; break;
    case Red: m.emissive={2.4f,.014f,.005f}; m.roughness=.21f; break;
    case White: m.emissive={3.7f,3.37f,2.91f}; m.roughness=.17f; break;
    case Amber: m.emissive={1.26f,.22f,.009f}; m.roughness=.23f; break;
    case Count: std::unreachable();
    }
    return m;
}

constexpr V trim{.021f,.024f,.028f}, dark{.005f,.007f,.009f};
constexpr V chrome{.65f,.72f,.76f}, steel{.175f,.198f,.215f};
constexpr V full{1}, garnet{.25f,.003f,.008f};

struct Coachwork {
    const vehicles::Spec spec;
    const bool trail;
    const float l,w,h,belt,bottom;
    std::array<Mesh,Count> meshes;

    explicit Coachwork(vehicles::Model kind)
        : spec(vehicles::spec(kind)), trail(kind==vehicles::Model::trail),
          l(spec.length*.5f),w(spec.width*.5f),h(spec.height),
          belt(trail?1.045f:.914f),bottom(trail?.245f:.158f) {}

    // The parametric skin is differentiated on its own grid, with split
    // charts at true creases. UV handedness follows the outward normal.
    template<class F>
    void patch(Finish f,V color,unsigned nu,unsigned nv,V outward,F fn) {
        auto &m=meshes[f];
        const auto base=uint32_t(m.vertices.size());
        const float tag=f==Paint?9.f:f==Window?10.f:.5f;
        // Sample each point once, then differentiate its neighbours on the
        // same grid. The fitted lights also need a surface normal per sample.
        const auto index=[=](unsigned i,unsigned j) { return base+j*(nu+1)+i; };
        for (unsigned j=0;j<=nv;++j) for (unsigned i=0;i<=nu;++i) {
            auto &vertex=m.vertices.emplace_back();
            vertex.uv={float(i)/nu,float(j)/nv};
            vertex.position=fn(vertex.uv.x,vertex.uv.y);
            vertex.albedo=color;
            vertex.metalRough={0,tag};
        }
        const auto sample=[&](unsigned i,unsigned j) {return m.vertices[index(i,j)].position;};
        const unsigned a=nu/2,b=nv/2;
        const auto mid=sample(a,b);
        const float sign=glm::dot(glm::cross(sample(a+1,b)-mid,sample(a,b+1)-mid),outward)<0?-1.f:1.f;
        for (unsigned j=0;j<=nv;++j) for (unsigned i=0;i<=nu;++i) {
            auto du=sample(std::min(nu,i+1),j)-sample(i>0?i-1:i,j);
            auto dv=sample(i,std::min(nv,j+1))-sample(i,j>0?j-1:j);
            const auto d=index(i,j);
            m.vertices[d].normal=sign*glm::normalize(glm::cross(du,dv));
            m.vertices[d].tangent={glm::normalize(du),sign};
            if (i&&j) {
                const uint32_t c=d-1, r=d-nu-1, p=r-1;
                if (sign>0) m.indices.insert(m.indices.end(),{p,r,d,p,d,c});
                else m.indices.insert(m.indices.end(),{p,d,r,p,c,d});
            }
        }
    }

    void box(Finish f,V color,V center,V u,V v,V t) {
        for(float s:{-1.f,1.f}) {
            patch(f,color,1,1,s*t,[&](float i,float j){return center+(2*i-1)*u+(2*j-1)*v+s*t;});
            patch(f,color,1,1,s*u,[&](float i,float j){return center+(2*i-1)*v+(2*j-1)*t+s*u;});
            patch(f,color,1,1,s*v,[&](float i,float j){return center+(2*i-1)*t+(2*j-1)*u+s*v;});
        }
    }

    float shoulder() const { return l-.26f; }
    float cowl() const { return l-.889f; }
    float drop() const { return trail?.081f:.119f; }
    float fenderTop(float x) const {
        const float d=std::max(0.f,(x-cowl())/(shoulder()-cowl()));
        return belt-drop()*d*d;
    }

    float side(float x,float z) const {
        const float bulge=bell((std::abs(x)-.5f*spec.base)/.38f);
        const float waist=bell((z-belt+.112f)/.066f);
        const float flank=.932f-.085f*square(z/belt-.58f) + .031f*bulge + .017f*waist
                         -.078f*bell((z-belt)/.069f)-.062f*bell((z-bottom)/.052f);
        const float shoulderRoll=(z-bottom)/(fenderTop(x)-bottom);
        const float wing=.946f-.132f*square(shoulderRoll-.49f)
                         -.048f*std::pow(shoulderRoll,8.f)+.018f*bulge;
        return w*std::lerp(flank,wing,glm::smoothstep(cowl(),shoulder(),x));
    }
    V hatch(float t,float z) const {
        const float rounded=std::sqrt(1.f-std::pow(std::abs(t),4.f));
        const float roll=.226f-.086f*bell((z-bottom)/.09f)
                                    -.051f*bell((z-belt)/.06f)+.027f*bell((z-bottom-.138f)/.08f);
        const float recess=.035f*bell((z-belt*.555f)/.127f)*bell(t/.42f);
        return {-shoulder()-rounded*(roll-recess),t*side(-shoulder(),z),z};
    }

    // One continuous chart from the underside (-.4) over the bumper crest
    // (0) and leading edge (1) to the windshield base (1.6). The transverse
    // coordinate turns toward the wheel at the tips instead of ending square.
    V profile(float t,float v) const {
        const float q=t*(1.46f-.46f*t*t);
        const float bow=1.f-t*t*(.27f+.73f*t*t);
        const float crest=bottom+.164f;
        const float edge=fenderTop(shoulder())+.036f*(1-q*q);
        const float reach=trail?.061f:.044f;
        if(v>1) {
            const float d=(1.6f-v)/.6f;
            const float x=std::lerp(cowl(),shoulder()+reach*bow,d);
            const float rise=.035f*(1-q*q);
            const float ridge=.037f*bell((std::abs(q)-.72f)/.145f);
            const float z=std::lerp(belt+rise,edge,d*d)
                         +d*(1-d)*(d*ridge-.040f*(1-q*q));
            const float atWing=std::lerp(cowl(),shoulder(),d);
            return {x,q*side(atWing,fenderTop(atWing)),z};
        }
        const float z=v<0 ? crest+.41f*v : crest+(edge-crest)*v*(1+.74f*v*(1-v));
        const float turn=v<0 ? .090f*square(v/.4f) :
                         (.238f-reach)*v*v*(.80f+.20f*v);
        const float flankZ=z-.036f*(1-q*q)*square(std::max(v,0.f));
        return {shoulder()+bow*(.238f-turn),q*side(shoulder(),flankZ),z};
    }

    // Round the hood break with a cubic Hermite segment. Its endpoints
    // share the tangents of the bumper and hood. Fade the radius out at
    // the fender boundary, where the side panel owns the same edge.
    V nose(float t,float v) const {
        const float radius=.185f*square(1-t*t*t*t);
        const float a=1-radius, b=1+radius;
        if(v<=a || v>=b) return profile(t,v);
        const float u=(v-a)/(b-a), r=1-u;
        const V start=profile(t,a), stop=profile(t,b);
        const V incoming=(start-profile(t,a-.001f))*1000.f;
        const V outgoing=(profile(t,b+.001f)-stop)*1000.f;
        return glm::mix(start,stop,u*u*(3-2*u)) + (b-a)*u*r*(r*incoming-u*outgoing);
    }

    void flank(float s) {
        const float half=spec.base*.5f, r=spec.radius, arch=r+.047f;
        const float gap=.016f;
        const V out=s*Y;
        auto point=[&](float x,float z){return V{x,s*side(x,z),z};};
        auto panel=[&](float left,float right) {
            patch(Paint,full,right-left>1.f?32:2,32,out,[&](float u,float v){
                const float x=std::lerp(left,right,u);
                return point(x,std::lerp(bottom,fenderTop(x),v));
            });
            patch(Black,trim,12,2,out,[&](float u,float v){
                return point(std::lerp(left,right,u),bottom+.068f*v)+(.003f+.014f*v)*out;
            });
        };
        panel(-shoulder(),-half-arch);
        panel(-half+arch,half-arch);
        panel(half+arch,shoulder());
        for(float e:{-1.f,1.f}) {
            const float cx=e*half;
            patch(Paint,full,36,28,out,[&](float u,float v) {
                const float x=cx-arch*std::cos(pi*u), z=r+arch*std::sin(pi*u);
                return point(x,std::lerp(z,fenderTop(x),v));
            });
            auto lip=[&](float u,float extra) {
                float a=pi*u;
                const float x=cx-(arch+extra)*std::cos(a), z=r+(arch+extra)*std::sin(a);
                return point(x,z);
            };
            patch(Black,dark,36,1,-Z,[&](float u,float v){return lip(u,0)+(gap-.265f*v)*out;});
            patch(trail?Black:Paint,trail?trim:full,36,4,out,[&](float u,float v){
                return lip(u,v*.034f)+(gap*(1-v)+.008f*std::sin(pi*v))*out;
            });
            for(float d:{-1.f,1.f}) {
                patch(Black,dark,1,1,-d*X,[&](float u,float v){
                    return point(cx+d*arch,std::lerp(bottom,r,u))+(gap-.265f*v)*out;
                });
                patch(Black,trim,2,2,out,[&](float u,float v){
                    return point(cx+d*(arch+.034f*v),std::lerp(bottom,r,u))+gap*(1-v)*out;
                });
            }
            patch(Black,dark,2,2,out,[&](float u,float v){
                return V(cx+arch*(2*u-1),s*(spec.track*.5f-.145f),std::lerp(bottom,r+arch,v));
            });
        }
        for(float x:{-half+arch+.056f,-.136f,half-arch-.15f}) {
            patch(Black,dark,1,32,out,[&](float u,float v){
                const float edge = x < -.5f ? -.29f*v*v : .059f*std::sin(pi*v);
                return point(x+edge+.0095f*u,std::lerp(bottom,belt,v))+.004f*out;
            });
        }
        for(float x:{-.63f,.094f}) {
            auto center=point(x,belt-.121f);
            box(Black,dark,center+.004f*out,.082f*X,.007f*Y,.015f*Z);
            box(Alloy,steel,center+.012f*out,.073f*X,.006f*Y,.009f*Z);
        }
    }

    void wheel(float e,float s) {
        const float r=spec.radius, width=trail?.122f:.114f;
        const V center{e*spec.base*.5f,s*spec.track*.5f,r};
        const V out=s*Y;
        auto radial=[](float a){return std::cos(a)*X+std::sin(a)*Z;};
        auto ring=[&](Finish f,V color,float r1,float r2,float d1,float d2) {
            const auto up=std::abs(d2-d1)<.020f?out:-X;
            patch(f,color,56,1,up,[&](float u,float v) {
                return center + radial(2*pi*u)*(r*std::lerp(r1,r2,v))+std::lerp(d1,d2,v)*out;
            });
        };
        // A single smooth carcass. The centre of each tread lies directly on
        // the same four support points used by vehicles::support.
        const float rim=trail?.58f:.666f;
        patch(Rubber,full,64,24,-X,[&](float u,float v) {
            const float t=2*v-1;
            const float cross=1-(1-rim)*square(square(square(t)));
            const float lateral=std::sin(t*pi*.5f);
            return center + radial(2*pi*u)*(cross*r) + width*lateral*out;
        });
        ring(Black,dark,.008f,.74f,-.10f,-.10f);
        ring(Black,trim,rim+.10f,rim+.112f,width+.001f,width+.001f);
        ring(Alloy,chrome,rim-.036f,rim+.009f,width+.004f,width+.002f);
        ring(Alloy,steel,rim-.056f,rim-.036f,.078f,width+.004f);
        ring(Alloy,V(.079f,.088f,.098f),.06f,rim-.085f,.068f,.068f);
        for (int i=0;i<16;++i) {
            const auto p=center+.445f*r*radial(2*pi*i/16.f)+.069f*out;
            box(Black,dark,p,.005f*X,.002f*Y,.005f*Z);
        }
        ring(Black,trim,.062f,.132f,.072f,.072f);
        box(Lens,V(.48f,.045f,.012f),center-.36f*r*X+.078f*out,.063f*X,.012f*Y,.075f*Z);
        const int count=trail?6:5;
        for(int i=0;i<count;++i) {
            const float angle=2*pi*i/count;
            const auto ray=radial(angle), tangent=radial(angle+pi*.5f);
            for(float j:{-1.f,1.f}) {
                const V p=center+.123f*r*ray+(width+.01f)*out;
                const V q=center+(rim-.022f)*r*radial(angle+j*.195f)+width*out;
                box(Alloy,chrome,(p+q)*.5f,.5f*(q-p),.009f*tangent,.011f*Y);
                box(Alloy,steel,(p+q)*.5f-.005f*out,.5f*(q-p),.015f*tangent,.012f*Y);
            }
            box(Black,dark,center+.036f*ray+(width+.021f)*out,.005f*X,.006f*Y,.005f*Z);
        }
        ring(Alloy,steel,.004f,.187f,width+.022f,width+.016f);
        ring(Alloy,chrome,.055f,.081f,width+.024f,width+.024f);
        ring(Black,dark,.186f,.187f,width+.016f,.073f);
    }

    // Tangent-continuous window surfaces meet a convex roof and a swept
    // beltline. Each pane gets a painted pillar and a separate black seal.
    template<class F>
    void pane(V out,F surface,float uMargin,float vMargin) {
        const std::array us{0.f,uMargin,uMargin+.015f,.985f-uMargin,1-uMargin,1.f};
        const std::array vs{0.f,vMargin,vMargin+.021f,.979f-vMargin,1-vMargin,1.f};
        for(int i=0;i<5;++i) for(int j=0;j<5;++j) {
            const int band=std::min({i,j,4-i,4-j});
            auto f=band==0?Paint:band==1?Black:Window;
            patch(f,band==1?dark:full,i==2?16:2,j==2?7:2,out,[&](float u,float v) {
                return surface(std::lerp(us[i],us[i+1],u),std::lerp(vs[j],vs[j+1],v));
            });
        }
    }

    void cabin() {
        const float back=-l+(trail?.39f:.441f), front=cowl();
        const float tail=back+(trail?.135f:.365f), lead=front-(trail?.614f:.705f);
        const float rim=trail?h-.045f:h;
        auto waist=[&](float t) {return std::lerp(back,front,t);};
        auto roof=[&](float u,float t) {
            const float x=std::lerp(tail,lead,u);
            const float pitch=2*u-1;
            const float z=rim-(.056f+.032f*std::max(0.f,pitch))*square(pitch)
                          -.083f*square(t)-.026f*std::pow(t,8.f);
            return V{x,t*w*(.712f+.041f*std::sin(pi*u)),z};
        };
        auto base=[&](float x,float t) {
            return V{x,t*side(x,belt),belt+.035f*(1-t*t)};
        };
        auto window=[&](float u,float t,float v) {
            V point=glm::mix(base(waist(u),t),roof(u,t),v);
            point.y+=t*.028f*std::sin(pi*v);
            point.x+=(u-.5f)*(.084f+.057f*u)*std::sin(pi*v);
            return point;
        };
        patch(Paint,full,24,24,Z,[&](float u,float v){return roof(u,2*v-1);});
        for(float s:{-1.f,1.f}) {
            for(unsigned i=0;i<2;++i) {
                constexpr float split=.526f;
                pane(s*Y,[&](float u,float v) {
                    const float x=i?std::lerp(split,1.f,u):u*split;
                    return window(x,s,v);
                },.051f,.062f);
            }
            // Black pillar cap, sill brightwork and the upper door reveal.
            patch(Black,dark,4,10,s*Y,[&](float u,float v) {
                return window(.482f+.088f*u,s,v)+s*.0035f*Y;
            });
            patch(Alloy,chrome,28,1,s*Y,[&](float u,float v){
                return window(u,s,.027f+.019f*v)+s*.004f*Y;
            });
            if(trail) {
                patch(Alloy,steel,18,8,Z,[&](float u,float v) {
                    const float a=2*pi*v;
                    const auto p=roof(.05f+.90f*u,s*.86f);
                    const float arch=h-roof(.5f,.86f).z-.018f;
                    return p+Z*(arch*std::sin(pi*u)+.018f*std::cos(a))+.024f*std::sin(a)*Y;
                });
            }
            // Ellipsoidal mirror and dark rearward-facing lens.
            const V root=window(.902f,s,.166f);
            const V center{root.x-.035f,s*(w-.10f),root.z+.012f};
            box(Black,trim,(root+center)*.5f,.036f*X,(center-root)*.52f,.029f*Z);
            patch(Paint,full,24,10,s*Y,[&](float u,float v){
                const float a=2*pi*u,b=(v-.5f)*3.11f;
                return center+V{.081f*std::cos(a)*std::cos(b),.1f*std::sin(a)*std::cos(b),.056f*std::sin(b)};
            });
            patch(Window,full,20,2,-X,[&](float u,float v){
                return center-.067f*X+(.02f+.98f*v)*(.089f*std::cos(2*pi*u)*Y+.044f*std::sin(2*pi*u)*Z);
            });
            const float edge=s>0?1.f:0.f;
            pane(s*X,[&](float u,float v){return window(edge,2*u-1,v);},.065f,.059f);
        }
        patch(Paint,full,32,12,Z,[&](float u,float v) {
            const float t=2*u-1;
            V p=glm::mix(base(back,t),hatch(t,belt),v);
            p.y+=t*(side(p.x,belt)-std::lerp(side(back,belt),side(-shoulder(),belt),v));
            p.z+=std::sin(v*pi)*(1-t*t)*(.017f+.058f*bell((std::abs(t)-.73f)/.112f));
            return p;
        });
        // Rear visor and central stop light under the trailing edge.
        const V trailing=roof(0,0);
        box(Black,trim,trailing-.032f*X-.043f*Z,.069f*X,.595f*w*Y,.016f*Z);
        box(Red,garnet,trailing-.103f*X-.042f*Z,.005f*X,.203f*Y,.008f*Z);
    }

    void plate(float e) {
        // Stamped registration panel, bezel and six raised glyphs.
        const V n=e*X, across=e*Y;
        const V c=e>0 ? (l-.020f)*X+(bottom+.306f)*Z : (l-.043f)*n+(belt*.548f)*Z;
        box(Black,dark,c-.016f*n,.022f*X,.264f*Y,.075f*Z);
        box(Alloy,V(.76f,.80f,.74f),c+.008f*n,.004f*X,.249f*Y,.062f*Z);
        box(Lens,V(.008f,.043f,.29f),c-.221f*across+.013f*n,.002f*X,.026f*Y,.061f*Z);
        for (float sign:{-1.f,1.f})
            box(Alloy,steel,c+.016f*n+.23f*sign*Y+.049f*Z,.004f*X,.004f*Y,.004f*Z);
        const auto digits=trail?std::array{0x77,0x5b,0x7f,0x07,0x66,0x3f}
                               :std::array{0x77,0x6d,0x07,0x3f,0x6f,0x7d};
        constexpr std::array<UV,7> offsets{{{0,1},{1,.5f},{1,-.5f},{0,-1},{-1,-.5f},{-1,.5f},{0,0}}};
        for(int i=0;i<6;++i) for(int j=0;j<7;++j) {
            if(!(digits[i] & (1<<j))) continue;
            auto p=offsets[j];
            const V center=c+.014f*n+(-.154f+.071f*i+p.x*.019f)*across+p.y*.043f*Z;
            box(Black,dark,center,.002f*X,(p.x?.004f:.021f)*Y,(p.x?.020f:.0045f)*Z);
        }
    }

    void front() {
        patch(Paint,full,96,80,X,[&](float u,float v) {
            return nose(2*u-1,2*v-.4f);
        });

        // All trim follows the skin. Offset the layers along the local normal
        // so the ends of the lenses can turn the corner without clipping.
        auto fitted=[&](float t,float v,float depth) {
            const auto du=nose(t+.001f,v)-nose(t-.001f,v);
            const auto dv=nose(t,v+.001f)-nose(t,v-.001f);
            return nose(t,v)+depth*glm::normalize(glm::cross(du,dv));
        };
        auto band=[&](Finish f,V color,float width,float taper,float low,float high,float depth) {
            patch(f,color,64,1+unsigned((high-low)*40),X,[&](float u,float v) {
                return fitted((2*u-1)*std::lerp(width,taper,v),std::lerp(low,high,v),depth);
            });
        };
        // Lower splitter, its brushed reveal, and the radiator opening.
        band(Black,trim,.94f,.92f,-.40f,-.244f,.003f);
        band(Alloy,steel,.82f,.81f,-.303f,-.286f,.005f);
        band(Black,dark,.62f,.46f,-.245f,.286f,.003f);
        for(int row=0;row<6;++row) {
            const float v=-.203f+.075f*row;
            band(Alloy,steel,.58f-.023f*row,.58f-.023f*row,v,v+.012f,.006f);
        }
        plate(1);
        // The upper ribbon under the badge leads into swept, tapered lamps.
        band(Lens,dark,.42f,.43f,.562f,.665f,.003f);
        band(Alloy,steel,.40f,.40f,.565f,.577f,.005f);
        for(float s:{-1.f,1.f}) {
            auto light=[&](Finish f,V color,float a,float b,float lo,float hi,float gap) {
                patch(f,color,36,1+unsigned(38*(hi-lo)),X,[&](float u,float v) {
                    const float r=std::lerp(a,b,u), sweep=(r-.36f)/.59f;
                    const float center=.616f+.142f*sweep*sweep;
                    const float span=.84f-.75f*std::pow(sweep,4.f);
                    return fitted(s*(r+.022f*v*(1-sweep)),center+std::lerp(lo,hi,v)*span,gap);
                });
            };
            light(Lens,dark,.343f,.95f,-.115f,.112f,.005f);
            light(Lens,steel,.372f,.914f,-.085f,.088f,.007f);
            light(White,full,.385f,.916f,.036f,.072f,.009f);
            light(White,full,.62f,.85f,-.068f,-.052f,.009f);
            light(Amber,V(.92f,.32f,.028f),.826f,.913f,-.045f,.019f,.010f);
            for(int k=0;k<5;++k) {
                const float r=.403f+.063f*k;
                light(White,full,r,r+.039f,-.047f,.008f,.010f);
            }
            // Outboard air curtains follow the lower bumper corners.
            auto vent=[&](float u,float v,float depth) {
                const float t=.734f+.043f*v-(1-u)*(.108f-.049f*v);
                return fitted(s*t,-.19f+v*.42f,depth);
            };
            patch(Black,dark,10,16,X,[&](float u,float v){return vent(u,v,.004f);});
            patch(Alloy,steel,2,16,X,[&](float u,float v){return vent(.94f+.06f*u,v,.006f);});
            for(unsigned k=1;k<=3;++k)
                patch(Black,trim,10,1,X,[&](float u,float v) {
                    return vent(u,.23f*k+.038f*v,.007f);
                });
        }
        emblem(fitted(0,.611f,.004f),glm::normalize(V(1,0,trail?.32f:.39f)));
    }

    void rear() {
        constexpr V n=-X;
        patch(Paint,full,72,56,n,[&](float u,float v){
            return hatch(2*u-1,std::lerp(bottom,belt,v));
        });
        // Deep valance with faceted bright edge, air intakes and side fins.
        auto strip=[&](Finish f,V color,float lo,float hi,float height,float thickness,float offset,float arc) {
            patch(f,color,2+unsigned(39*std::abs(lo-hi)),1+unsigned(thickness/.012f),n,[&](float u,float v) {
                const float t=std::lerp(lo,hi,u),z=height+arc*square(t)+v*thickness;
                return hatch(t,z)+offset*n;
            });
        };
        strip(Black,trim,-.98f,.98f,bottom+.009f,.157f,.005f,.036f);
        strip(Black,dark,-.74f,.74f,bottom+.026f,.107f,.008f,.018f);
        strip(Alloy,steel,-.92f,.92f,bottom+.016f,.014f,.011f,.040f);
        // The bumper crest locates the front and back extents of the OBB.
        const float ridge=bottom+.150f;
        patch(Paint,full,56,10,n,[&](float u,float v) {
            const float t=2*u-1,z=ridge+.034f*(2*v-1)+t*t*.034f;
            V p=hatch(t,z);
            const float roll=std::sin(pi*v);
            p.x=std::lerp(p.x,-l,roll*square(1-t*t)*square(1-t*t));
            return p;
        });
        for(int i=-5;i<=5;++i) {
            const float t=i*.119f;
            const auto c=hatch(t,bottom+.077f);
            box(Black,trim,c-.006f*n,.017f*X,.008f*Y,.034f*Z);
        }
        for(float s:{-1.f,1.f}) {
            strip(Black,dark,.765f*s,.934f*s,bottom+.103f,.14f,.009f,.023f);
            strip(Lens,garnet,.78f*s,.919f*s,bottom+.203f,.024f,.013f,.023f);
            for(int j=0;j<3;++j)
                strip(Black,trim,.781f*s,.927f*s,bottom+.122f+.024f*j,.011f,.014f,.023f);
        }
        // Recess the plate below the hatch release.
        constexpr float panel=.548f;
        strip(Black,trim,-.423f,.423f,panel*belt-.085f,.172f,.003f,.008f);
        plate(-1);

        const float line=belt-.14f;
        auto light=[&](Finish f,V color,float a,float b,float z0,float z1,float depth,float taper) {
            patch(f,color,2+unsigned(52*std::abs(a-b)),1+unsigned((z1-z0)/.013f),n,[&](float u,float v){
                const float t=std::lerp(a,b,u);
                const float y=std::abs(t);
                const float rise=.047f*y*y;
                const float z=line+rise+std::lerp(z0,z1,v)*(1.f+taper*y*y);
                return hatch(t,z)+depth*n;
            });
        };
        light(Lens,dark,-.981f,.981f,-.037f,.046f,.006f,.69f);
        light(Lens,garnet,-.978f,.978f,-.013f,.032f,.008f,.50f);
        light(Red,garnet,-.964f,.964f,.009f,.021f,.011f,.51f);
        strip(Black,dark,-.64f,.64f,line-.098f,.008f,.004f,.041f);
        for (float s:{-1.f,1.f}) {
            light(Lens,garnet,.491f*s,.974f*s,-.031f,.039f,.009f,.69f);
            light(Red,garnet,.516f*s,.957f*s,.010f,.028f,.014f,.46f);
            light(Red,garnet,.673f*s,.943f*s,-.023f,-.014f,.014f,.53f);
            light(Amber,V(.9f,.23f,.005f),.933f*s,.964f*s,-.025f,.004f,.015f,.52f);
            for(unsigned k=0;k<7;++k) {
                const float t=.541f+.051f*k;
                light(Red,garnet,s*t,s*(t+.024f),-.013f,.001f,.015f,.63f);
            }
            // Canted rear hatch joints.
            patch(Black,dark,1,45,n,[&](float u,float v){
                const float t=.7f+.047f*std::sin(v*pi);
                return hatch(s*(t+.009f*u),std::lerp(bottom+.211f,belt,v))+.0038f*n;
            });
        }
        emblem(hatch(0,line+.004f),n);
    }

    void emblem(V badge,V n) {
        const V vertical{ -n.z*std::copysign(1.f,n.x),0,std::abs(n.x) };
        const auto seal=[&](Finish f,V tint,float radius,float offset) {
            patch(f,tint,32,1,n,[&](float u,float v){
                return badge+offset*n+radius*(.08f+.92f*v)*(std::cos(u*2*pi)*Y+.78f*std::sin(u*2*pi)*vertical);
            });
        };
        seal(Alloy,chrome,.052f,.019f);
        seal(Lens,dark,.045f,.021f);
        for(float s:{-1.f,1.f}) {
            const V p=badge+.023f*n+.017f*s*Y;
            box(Alloy,chrome,p,.002f*n,.015f*s*Y+.012f*vertical,.004f*vertical);
        }
    }
    CarMeshes build() {
        cabin();
        front();
        rear();
        for(float s:{-1.f,1.f}) {
            flank(s);
            for(float e:{-1.f,1.f}) wheel(e,s);
        }
        box(Black,dark,(bottom+.018f)*Z,(l-.18f)*X,(spec.track*.5f-.15f)*Y,.018f*Z);
        CarMeshes car;
        car.driverEye={.04f,.30f,.80f*h};
        for(unsigned i=0;i<Count;++i) {
            auto& mesh=meshes[i];
            mesh.finalize();
            car.parts.push_back({std::make_shared<Mesh>(std::move(mesh)),finish(Finish(i),trail),i==Window});
        }
        return car;
    }
};
} // namespace

CarMeshes car(vehicles::Model model) { return Coachwork(model).build(); }
} // namespace omg::xiangzhou
