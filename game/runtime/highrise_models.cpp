#include "game/runtime/highrise_models.hpp"
#include "engine/settlement/furnishing_items.hpp"
#include <algorithm>

namespace omg::highrise {
namespace {
using namespace city::home::craft;
using city::home::Finish;
using city::home::Vec;

constexpr Paint laminate{{.54f,.43f,.29f}, Finish::Parquet, .39f};
constexpr Paint warmWhite{{.73f,.77f,.76f}, Finish::Lacquer, .45f};
constexpr Paint upholstery{{.095f,.167f,.181f}, Finish::Linen, .79f};
constexpr Paint felt{{.25f,.36f,.37f}, Finish::Linen, .89f};
constexpr Paint screen{{.034f,.076f,.10f}, Finish::Ceramic, .21f};
constexpr Paint highlight{{.26f,.60f,.67f}, Finish::Luminous, .44f};

void desk(const Maker &m, double w, double d, double h, bool meeting) {
    const auto top = meeting ? walnut : laminate;
    m.soft({0,0,h-.021}, {w,d,.042}, .019, top);
    for(double s : {-1.,1.}) {
        const double x = s*(w*.5-(meeting?.38:.065));
        m.box({x,0,h-.063},{.043,d-.112,.044},iron);
        for(double q : {-1.,1.}) {
            const double y=q*(d*.5-.09);
            m.rod({x,y,.028},{x,y*.84,h-.049},.023,iron);
            m.turn({x,y,0.},{{.031,0.},{.031,.021},{.023,.026}},ink,10);
        }
    }
    if (meeting) {
        m.box({0,0,h-.001},{.46,.115,.004},iron);
        for (double x : {-.22,.22}) {
            auto notes=m.at({x,d*.3,h+.001});
            journal(notes,teal);
        }
    } else {
        m.box({0,-d*.5+.123,h-.091},{w-.14,.078,.076},iron);
        m.soft({0,.15,h+.007},{.315,.101,.014},.006,ink);
        for(int r=0;r<4;++r)
            for(int c=0;c<13;++c)
                m.box({.021*(c-6),.124+r*.017,h+.015},{.017,.013,.007},steel);
        m.soft({.248,.159,h+.014},{.064,.108,.028},.014,ink);
    }
}
void chair(const Maker &m, double w, double d, double h) {
    m.turn({0,.015,.065},{{.054,0},{.054,.088},{.031,.112},{.027,h*.36}},steel,16);
    for (int i=0;i<5;++i) {
        const auto angle=i*tau/5;
        Vec dir{std::cos(angle),std::sin(angle),0};
        const auto end=dir*(std::min(w,d)*.42);
        m.rod({0,0,.132},end+Z*.064,.019,iron);
        auto roller=m.at(end+Z*.033,dir,{std::sin(angle),-std::cos(angle),0});
        roller.turn({},{{.032,-.02},{.033,-.014},{.033,.014},{.032,.020}},ink,14,true);
    }
    m.soft({0,.015,h*.445},{w*.78,d*.73,h*.082},.034,upholstery);
    m.rod({0,-d*.2,h*.378},{0,-d*.35,h*.66},.026,iron);
    const auto back=m.tilted({0,-d*.33,h*.737},.15);
    back.soft({}, {w*.77,.085,h*.50}, .037, iron);
    back.soft({0,.021,-.008},{w*.70,.052,h*.43},.025,felt);
    for (double s : {-1.,1.}) {
        m.rod({s*w*.36,-.08,h*.42},{s*w*.43,-.08,h*.61},.014,iron);
        m.soft({s*w*.43,.015,h*.625},{w*.092,d*.49,.033},.013,ink);
    }
}
void monitor(const Maker &m,double w,double d,double h) {
    m.soft({0,0,.012},{w*.5,d,.022},.009,iron);
    m.rod({0,-d*.19,.024},{0,-d*.25,h*.55},.021,iron);
    auto b=m.tilted({0,-d*.22,h*.64},.09);
    b.soft({}, {w,.035,h*.68}, .013,ink);
    b.box({0,.018,.001},{w*.945,.002,h*.61},screen);
    b.panel({0,.0193,h*.249},-X*(w*.87),Z*.016,highlight);
    for (int j=0;j<7;++j)
        b.panel({-.085+.006*j,.020,.055-.023*j}, -X*(.23-.017*(j%4)),Z*.0055,teal);
    b.panel({w*.44,.0195,-h*.319},-X*.014,Z*.004,highlight);
}
void reception(const Maker &m, double w,double d,double h) {
    m.soft({0,.091,h*.47},{w-.06,d-.15,h*.86},.055,warmWhite);
    m.soft({0,.033,.062},{w-.15,d-.16,.122},.024,iron);
    m.soft({0,.086,h-.036},{w,d-.072,.065},.044,walnut);
    m.box({0,d*.5-.043,h*.715},{w-.17,.025,.017},brass);
    for (int i=0;i<36;++i)
        m.soft({w*(i/36.-.49)+w/72.,d*.5-.028,h*.39},{w/58.,.022,h*.58},.008,oak);
    m.soft({w*.15,d*.18,h-.19},{w*.57,d*.32,.045},.021,porcelain);
    journal(m.at({-.98,.055,h-.002}),teal);
}
void pantry(const Maker &m,double w,double d,double h) {
    m.box({0,0,.06},{w-.095,d-.089,.12},iron);
    m.soft({0,0,h*.52},{w-.025,d-.03,h*.87},.018,warmWhite);
    const double pitch=w/5;
    for (int i=0;i<5;++i) {
        const double x=(i-2)*pitch;
        m.soft({x,d*.5-.026,h*.515},{pitch-.012,.038,h*.8},.009,i%2?oak:warmWhite);
        m.rod({x-.075,d*.5-.008,h*.84},{x+.075,d*.5-.008,h*.84},.008,iron);
    }
    m.soft({0,0,h-.022},{w,d,.044},.017,porcelain);
}
}

Mesh fixtureMesh(const hillside::Prop &p) {
    const auto t=std::string_view(p.asset);
    auto substitute=p;
    if(t=="side_cabinet") substitute.asset="nightstand";
    if(t!="office_desk" && t!="office_chair" && t!="divider" && t!="monitor" &&
       t!="meeting_table" && t!="reception" && t!="coffee_machine" && t!="pantry")
        return hillside::propMesh(hillside::StylePack::UrbanModern,substitute);
    city::home::Fitout fit;
    const Maker m{fit};
    const auto w=p.box.half.x*2, d=p.box.half.y*2, h=p.box.half.z*2;
    if(t=="office_desk" || t=="meeting_table") desk(m,w,d,h,t=="meeting_table");
    else if(t=="office_chair") chair(m,w,d,h);
    else if(t=="monitor") monitor(m,w,d,h);
    else if(t=="divider") {
        m.soft({0,0,h*.5},{w,d,h},.016,felt);
        for(double s : {-1.,1.}) m.box({s*w*.47,0,.032},{.036,d,.064},iron);
    } else if(t=="reception") reception(m,w,d,h);
    else if(t=="pantry") pantry(m,w,d,h);
    else {
        m.soft({0,0,h*.49},{w,d,h*.96},.025,iron);
        m.soft({0,d*.31,h*.35},{w*.71,d*.39,h*.15},.012,steel);
        m.soft({0,d*.36,h*.69},{w*.76,d*.30,h*.24},.018,ink);
        m.box({0,d*.51,h*.69},{w*.36,.003,h*.086},highlight);
        tea(m.at({0,d*.37,h*.428}));
    }
    // Only authored parts live in the semantic envelope. Normalize any
    // bevel, tabletop detail or wheel overshoot back into that envelope.
    auto &mesh=fit.mesh;
    mesh.finalize();
    const auto mid=(mesh.bounds.minimum+mesh.bounds.maximum)*.5f;
    const glm::vec3 span=mesh.bounds.maximum-mesh.bounds.minimum;
    const glm::vec3 size{w,d,h};
    const auto scale=glm::min(size/span,glm::vec3(1.f));
    for(auto &v:mesh.vertices) {
        v.position=(v.position-mid)*scale;
        v.position.z += .5f*(span.z*scale.z-size.z);
        v.normal=glm::normalize(v.normal/scale);
        v.tangent=glm::vec4(glm::normalize(glm::vec3(v.tangent)*scale),v.tangent.w);
    }
    mesh.finalize();
    return std::move(mesh);
}
}
