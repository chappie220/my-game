#include "game/runtime/street_furniture.hpp"
#include "game/runtime/foliage.hpp"
#include "game/runtime/nature_assets.hpp"
#include "engine/logging/log.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <cmath>
#include <format>
#include <memory>
#include <numbers>
#include <utility>

namespace omg::settlement::walkable {
glm::vec3 diffuserEmission(float demand) {
    return glm::vec3{1.f,.77f,.49f}*(.23f+5.2f*demand);
}

namespace {
using V=glm::vec3;
constexpr V up{0,0,1}, across{1,0,0}, road{0,-1,0};
constexpr float tau=2.f*std::numbers::pi_v<float>;
constexpr V iron{.038f,.047f,.052f}, charcoal{.091f,.108f,.12f};
using Instances=std::vector<glm::mat4>;

struct Model {
    Mesh mesh;

    void quad(V a,V b,V c,V d,V color) {
        const auto n=glm::normalize(glm::cross(b-a,d-a));
        const auto t=glm::normalize(b-a);
        const auto base=unsigned(mesh.vertices.size());
        for (V p:{a,b,c,d})
            mesh.vertices.push_back({p,n,color,{0,.5f},{glm::dot(p,t),glm::dot(p,glm::cross(n,t))},{t,1}});
        mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3});
    }
    void box(V center,V half,V color) {
        for (int i=0;i<3;++i) {
            V n{},u{},v{};
            const int j=(i+1)%3,k=(i+2)%3;
            n[i]=half[i]; u[j]=half[j]; v[k]=half[k];
            quad(center+n-u-v,center+n+u-v,center+n+u+v,center+n-u+v,color);
            quad(center-n+u-v,center-n-u-v,center-n-u+v,center-n+u+v,color);
        }
    }
    // Elliptical stations share an X axis. Their second axis follows the
    // bend from the vertical shaft to the horizontal outreach.
    struct Ring { V center; float width,height,angle; };
    void sweep(std::span<const Ring> path,V color,unsigned sides=20) {
        auto point=[&](const Ring &r,unsigned i) {
            const float a=tau*float(i%sides)/float(sides);
            const V lateral{0,std::cos(r.angle),std::sin(r.angle)};
            return r.center+across*(r.width*std::cos(a))+lateral*(r.height*std::sin(a));
        };
        for (std::size_t j=1;j<path.size();++j) {
            const auto &a=path[j-1],&b=path[j];
            for (unsigned i=0;i<sides;++i)
                quad(point(a,i),point(a,i+1),point(b,i+1),point(b,i),color);
        }
        for (bool last:{false,true}) {
            const auto &r=last?path.back():path.front();
            const V n=(last?1.f:-1.f)*V{0,-std::sin(r.angle),std::cos(r.angle)};
            const auto base=unsigned(mesh.vertices.size());
            for (unsigned i=0;i<sides;++i) {
                const V pos=point(r,last?i:sides-i);
                mesh.vertices.push_back({pos,n,color,{0,.5f},{pos.x,pos.z},{1,0,0,1}});
                if (i>=2) mesh.indices.insert(mesh.indices.end(),{base,base+i-1,base+i});
            }
        }
    }
};

void treePit(Model &stone,Model &grate) {
    constexpr float w=float(pitHalfLength),d=float(pitHalfWidth);
    constexpr V granite{.33f,.31f,.275f};
    auto corners=[](float x,float y,float z) {
        return std::array<V,4>{{{-x,-y,z},{x,-y,z},{x,y,z},{-x,y,z}}};
    };
    const auto rim=corners(w,d,0);
    const auto bevel=corners(w-.062f,d-.062f,0);
    const auto lip=corners(w-.078f,d-.078f,-.015f);
    const auto bottom=corners(w-.078f,d-.078f,-.068f);
    for (unsigned i=0;i<4;++i) {
        const unsigned j=(i+1)%4;
        stone.quad(rim[i],rim[j],bevel[j],bevel[i],granite);
        stone.quad(bevel[i],bevel[j],lip[j],lip[i],granite*.82f);
        stone.quad(lip[i],lip[j],bottom[j],bottom[i],granite*.46f);
    }
    stone.quad(bottom[0],bottom[1],bottom[2],bottom[3],{.046f,.022f,.009f});
    // Recessed chipped mulch under the open slots and around the root flare.
    for (int i=0;i<114;++i) {
        const float x=.01f*float((i*37)%123-61), y=.01f*float((i*43)%57-28);
        const V p{x,y,-.067f},u=.019f*V{std::cos(float(i)),std::sin(float(i)),.08f};
        const auto v=glm::cross(up,u)*.32f;
        stone.quad(p-u-v,p+u-v,p+u+v,p-u+v,V{.118f,.059f,.022f}*(.63f+.11f*(i%5)));
    }
    // Two removable gratings meet around a 480 mm clear trunk aperture.
    for (float s:{-1.f,1.f}) {
        grate.box({0,s*.293f,-.016f},{.642f,.019f,.016f},iron);
        grate.box({s*.625f,0,-.016f},{.017f,.274f,.016f},iron);
        grate.box({s*.257f,0,-.016f},{.017f,.274f,.016f},iron);
        grate.box({0,s*.257f,-.016f},{.24f,.017f,.016f},iron);
        grate.box({s*.441f,0,-.016f},{.167f,.014f,.016f},iron);
        for (int i=0;i<9;++i)
            for (float row:{-1.f,1.f})
                grate.box({s*(.290f+.0375f*i),row*.144f,-.016f},{.009f,.13f,.016f},iron);
    }
}

void lamp(Model &steel,Model &alloy,Model &lens) {
    using Ring=Model::Ring;
    constexpr V silver{.255f,.29f,.32f};
    std::vector<Ring> mast;
    auto section=[&](float z,float r){mast.push_back({up*z,r,r,0});};
    section(0,.183f); section(.032f,.183f); section(.047f,.17f);
    section(.047f,.131f); section(.081f,.131f); section(.126f,.109f);
    section(.19f,.099f); section(.94f,.092f); section(.972f,.1f);
    section(1.015f,.1f); section(1.048f,.078f); section(5.86f,.052f);
    constexpr float bend=.77f, reach=float(armReach), horizontal=tau*.25f;
    for (int i=1;i<=12;++i) {
        const float a=horizontal*i/12.f;
        const V center=road*(bend*(1-std::cos(a)))+up*(5.86f+bend*std::sin(a));
        mast.push_back({center,.052f,.052f,a});
    }
    mast.push_back({road*reach+up*6.63f,.047f,.047f,horizontal});
    steel.sweep(mast,charcoal,24);
    for (unsigned i=0;i<6;++i) {
        const float a=tau*i/6.f;
        const V p=.151f*V{std::cos(a),std::sin(a),0};
        const std::array bolts{Ring{p+up*.047f,.014f,.014f,0},
                               Ring{p+up*.068f,.014f,.014f,0}};
        alloy.sweep(bolts,silver,6);
    }
    // Recessed access panel on the sidewalk side, with a raised rim and lock.
    steel.box({0,.091f,.531f},{.055f,.01f,.205f},V(.017f));
    steel.box({0,.102f,.531f},{.046f,.004f,.192f},charcoal*1.55f);
    alloy.box({0,.108f,.668f},{.011f,.003f,.009f},silver);
    const float z=float(lampHeight)-.15f;
    auto body=[&](float y,float offset,float width,float height) {
        return Ring{road*(reach+y)+up*(z+offset),width,height,horizontal};
    };
    const std::array housing{
        body(-.16f,-.10f,.067f,.064f),body(-.065f,-.084f,.083f,.08f),
        body(.055f,-.057f,.15f,.108f),body(.235f,-.042f,.198f,.104f),
        body(.535f,-.055f,.185f,.08f),body(.688f,-.061f,.133f,.055f),
        body(.746f,-.066f,.049f,.027f)};
    alloy.sweep(housing,silver*.72f,24);
    for (int i=-3;i<=3;++i) {
        const float x=.032f*i;
        alloy.box({x,-reach-.27f,z+.044f-.005f*std::abs(i)},
                  {.008f,.157f,.035f},silver*.58f);
    }
    // The dark visor wraps the optical tray. A narrow gasket separates
    // each LED bank from the cast shell.
    const V center{0,-float(lensReach),float(lensHeight)+.028f};
    steel.box(center,{.139f,.243f,.025f},iron);
    for (int i=-1;i<=1;++i)
        lens.box(center+V{.083f*i,0,-.028f},{.038f,.217f,.006f},{1.f,.93f,.78f});
}
}

std::size_t appendStreetFixtures(std::vector<Draw> &out,std::span<const StreetProp> props) {
    Model pit,grate,steel,alloy,lens;
    treePit(pit,grate);
    lamp(steel,alloy,lens);
    auto pits=std::make_shared<Instances>(),lamps=std::make_shared<Instances>();
    Instances trees;
    for (const auto &o:props) {
        const auto pose=glm::translate(glm::mat4(1),V(o.center.x,o.center.y,sidewalkZ));
        if (o.mesh==PropMesh::Lamp)
            lamps->push_back(glm::rotate(pose,o.center.y>0 ? 0.f : tau*.5f,up));
        else {
            pits->push_back(pose);
            const auto form=treeForm(o.variation);
            auto trunk=glm::rotate(pose,float(form.yaw),up);
            trunk=glm::rotate(trunk,tau*.25f,across);
            trees.push_back(glm::scale(trunk,V(form.radiusX/2.4,form.height/6.4,form.radiusY/2.4)));
        }
    }
    const auto first=out.size();
    const auto tree=env::streetTreeMesh();
    auto triangles=tree->indices.size()/3*trees.size();
    env::Foliage::batch(out,tree,std::move(trees),true,true);
    auto batch=[&](Model &model,const std::shared_ptr<Instances> &group,float metal,float rough,bool casts=true) {
        model.mesh.finalize();
        triangles+=model.mesh.indices.size()/3*group->size();
        auto mesh=std::make_shared<Mesh>(std::move(model.mesh));
        Material material;
        material.metallic=metal;
        material.roughness=rough;
        Draw draw{mesh,0,unsigned(mesh->indices.size()),true,casts,glm::mat4(1),material};
        draw.instances=group;
        out.push_back(std::move(draw));
    };
    batch(pit,pits,0,.87f);
    batch(grate,pits,.71f,.48f);
    batch(steel,lamps,.56f,.44f);
    batch(alloy,lamps,.79f,.32f);
    batch(lens,lamps,.04f,.18f,false);
    log(LogLevel::info,std::format("Street fixtures trees={} lamps={} batches={} triangles={}",
        pits->size(),lamps->size(),out.size()-first,triangles));
    return out.size()-1;
}
}
