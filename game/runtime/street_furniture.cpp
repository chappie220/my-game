#include "game/runtime/street_furniture.hpp"
#include "game/runtime/foliage.hpp"
#include "game/runtime/city_maps.hpp"
#include "game/runtime/nature_assets.hpp"
#include "engine/logging/log.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>
#include <numbers>
#include <utility>
#include <optional>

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

namespace {
using Map=env::CityMap;

void tag(Model &model,Map map,V gain) {
    for(auto &v:model.mesh.vertices) {
        v.metalRough={0.f,33.f+unsigned(map)};
        v.albedo*=gain;
    }
}

Model fixture(PropMesh kind) {
    Model stone,steel,boards;
    using enum PropMesh;
    switch(kind) {
    case Bench:
        for(float side:{-1.f,1.f}) {
            stone.box({side*.658f,0,.154f},{.101f,.245f,.154f},V(.98f));
            steel.box({side*.658f,0,.356f},{.056f,.26f,.05f},V(.48f));
            steel.box({side*.658f,-.236f,.62f},{.031f,.037f,.235f},V(.44f));
            steel.box({side*.658f,.133f,.521f},{.021f,.023f,.08f},V(.44f));
            boards.box({side*.658f,-.033f,.61f},{.034f,.199f,.021f},V(1.1f));
        }
        for(int j=-2;j<=2;++j)
            boards.box({0,j*.098f+.04f,.428f},{.905f,.043f,.024f},V(1.f+.045f*j));
        for(int j=0;j<3;++j)
            boards.box({0,-.179f-.014f*j,.616f+j*.105f},{.896f,.025f,.046f},V(1.04f-.047f*j));
        break;
    case Bins:
        for(float s:{-1.f,1.f}) {
            const float x=s*.22f;
            const V code=s>0?V(.18f,.85f,.58f):V(.26f,.59f,1.2f);
            steel.box({x,0,.342f},{.187f,.221f,.342f},V(.57f));
            steel.box({x,0,.674f},{.207f,.234f,.041f},code);
            steel.box({x,0,.717f},{.133f,.162f,.003f},V(.026f));
            for(float hand:{-1.f,1.f}) {
                steel.box({x+hand*.176f,0,.82f},{.012f,.204f,.107f},V(.46f));
                steel.box({x,hand*.224f,.474f},{.117f,.006f,.041f},code);
            }
            steel.box({x,0,.957f},{.211f,.24f,.036f},code);
        }
        break;
    case Bollard: {
        const std::array lower{Model::Ring{{},.114f,.114f,0},
            Model::Ring{up*.086f,.114f,.114f,0},Model::Ring{up*.115f,.077f,.077f,0},
            Model::Ring{up*.714f,.069f,.069f,0}};
        const std::array stripe{lower.back(),Model::Ring{up*.762f,.069f,.069f,0}};
        const std::array cap{stripe.back(),Model::Ring{up*.787f,.069f,.069f,0},
                              Model::Ring{up*.809f,.038f,.038f,0}};
        steel.sweep(lower,V(.52f),12);
        steel.sweep(stripe,{2.2f,1.74f,.34f},12);
        steel.sweep(cap,V(.49f),12);
        break;
    }
    case Cabinet:
        stone.box({0,0,.072f},{.438f,.19f,.072f},V(.69f));
        steel.box({0,0,.638f},{.422f,.175f,.498f},V(.79f,.96f,.85f));
        steel.box({0,0,1.159f},{.445f,.20f,.025f},V(.72f));
        for(float s:{-1.f,1.f}) {
            steel.box({s*.207f,.18f,.625f},{.199f,.012f,.452f},V(.88f,1.f,.92f));
            steel.box({s*.044f,.196f,.732f},{.015f,.005f,.046f},V(.31f));
            for(int i=0;i<6;++i)
                steel.box({s*.205f,.194f,.234f+.027f*i},{.146f,.004f,.006f},V(.22f));
        }
        break;
    case Planter:
        stone.box({0,0,.19f},{.794f,.265f,.19f},V(.81f));
        stone.box({0,0,.388f},{.819f,.29f,.042f},V(.99f));
        boards.box({0,0,.431f},{.758f,.223f,.004f},{.18f,.119f,.096f});
        break;
    case Tree: case Lamp: std::unreachable();
    }
    tag(stone,Map::limestone,V(1.f));
    tag(steel,Map::steel,V(1.f));
    tag(boards,Map::timber,V(1.04f,.92f,.73f));
    for(auto *source:{&boards.mesh,&steel.mesh}) {
        const auto base=unsigned(stone.mesh.vertices.size());
        for(auto i:source->indices) stone.mesh.indices.push_back(base+i);
        stone.mesh.vertices.insert(stone.mesh.vertices.end(),source->vertices.begin(),source->vertices.end());
    }
    return stone;
}

// Use the Phase 1 broadleaf variants. Train their low forks above the
// pedestrian envelope and fit the horizontal reach to the reserved radius.
std::shared_ptr<const Mesh> avenueTree(unsigned variant) {
    auto tree=std::make_shared<Mesh>(*env::natureMesh(env::Element::secondary,true,variant));
    float radius=0;
    for(const auto &v:tree->vertices)
        radius=std::max(radius,std::hypot(v.position.x,v.position.z));
    const float top=tree->bounds.maximum.y;
    for(auto &v:tree->vertices) {
        const float z=v.position.y;
        const float h=z<.46f ? .414f/.46f : .586f/(top-.46f);
        const V scale{1.f/radius,h,1.f/radius};
        v.position=v.position*scale+V(0,z<.46f?0:.414f-h*.46f,0);
        v.normal=glm::normalize(v.normal/scale);
        v.tangent={glm::normalize(V(v.tangent)*scale),v.tangent.w};
    }
    tree->finalize();
    return tree;
}
}

std::optional<std::size_t> appendPlanetFixtures(std::vector<Draw> &out,std::span<const StreetProp> props) {
    using enum PropMesh;
    std::array<Instances,7> items;
    std::array<Instances,5> trees;
    Instances foliage;
    for(const auto &p:props) {
        auto model=glm::translate(glm::mat4(1),V(p.center.x,p.center.y,p.seat.height));
        if(p.mesh==Tree) {
            const auto &n=p.seat.normal;
            auto plate=glm::scale(model,V(1,p.pitWidth/pitHalfWidth,1));
            plate[0].z=float(-n.x/n.z);
            plate[1].z=float(-n.y/n.z)*plate[1].y;
            items[unsigned(Tree)].push_back(plate);
            auto form=treeForm(p.variation);
            auto tree=glm::rotate(model,float(form.yaw),up);
            tree=glm::rotate(tree,tau*.25f,across);
            trees[p.variation%trees.size()].push_back(glm::scale(tree,V(form.radiusX,form.height,form.radiusY)));
            continue;
        }
        const float angle=p.center.y>0?0.f:tau*.5f;
        model=glm::rotate(model,angle,up);
        if(p.mesh==Planter)
            for(int j=-2;j<=2;++j) {
                auto shrub=glm::translate(model,V(.282f*j,0,.433f));
                shrub=glm::rotate(shrub,tau*.25f,across);
                shrub=glm::rotate(shrub,j*2.4f,V(0,1,0));
                foliage.push_back(glm::scale(shrub,V(.168f,.23f,.168f)));
            }
        items[unsigned(p.mesh)].push_back(model);
    }
    for(unsigned i=0;i<trees.size();++i) {
        if(trees[i].empty()) continue;
        env::Foliage::batch(out,avenueTree(i),std::move(trees[i]),true,true,env::Stage::mature,
            V(.79f+.049f*i,.99f-.035f*i,.81f-.034f*i));
    }
    if(!foliage.empty())
        env::Foliage::batch(out,env::natureMesh(env::Element::shrub,true,1),std::move(foliage),true,true);
    auto batch=[&](Model model,const Instances &group,const Material &mat,bool shadow=true) {
        if(group.empty()) return;
        model.mesh.finalize();
        auto mesh=std::make_shared<Mesh>(std::move(model.mesh));
        Draw draw{mesh,0,unsigned(mesh->indices.size()),true,shadow,glm::mat4(1),mat};
        draw.instances=std::make_shared<Instances>(group);
        out.push_back(std::move(draw));
    };
    const auto &atlas=env::cityAtlas();
    Model rim,grate,mast,alloy,lens;
    treePit(rim,grate);
    lamp(mast,alloy,lens);
    tag(rim,Map::limestone,V(2.4f));
    tag(grate,Map::steel,V(9.f));
    tag(mast,Map::steel,V(7.f));
    tag(alloy,Map::steel,V(4.f));
    batch(std::move(rim),items[unsigned(Tree)],atlas);
    batch(std::move(grate),items[unsigned(Tree)],atlas);
    const auto &lamps=items[unsigned(Lamp)];
    batch(std::move(mast),lamps,atlas);
    batch(std::move(alloy),lamps,atlas);
    for(auto type:{Bench,Bins,Bollard,Cabinet,Planter})
        batch(fixture(type),items[unsigned(type)],atlas);
    // Extend the foundations to the lowest point on each footprint.
    // Lamp lenses and light emitters retain a common height.
    Model pads;
    for(const auto &o:props) if(o.mesh!=Tree) {
        auto pad=[&](double x,double w,double d) {
            const auto z=o.seat.height-o.seat.embed*.5;
            pads.box(V(x,o.center.y,z),V(w,d,o.seat.embed*.5+.001),V(.61f));
        };
        if(o.mesh==Bench) {
            for(double side:{-1.,1.}) pad(o.center.x+side*.658,.10,.244);
        } else if(o.mesh==Lamp || o.mesh==Bollard) {
            pad(o.center.x,o.half.x*.71,o.half.y*.71);
        } else pad(o.center.x,o.half.x*.97,o.half.y*.95);
    }
    if(!pads.mesh.indices.empty()) {
        tag(pads,Map::limestone,V(1.));
        batch(std::move(pads),Instances{glm::mat4(1)},atlas);
    }
    if(lamps.empty()) return std::nullopt;
    Material light;
    light.metallic=.04f;
    light.roughness=.18f;
    batch(std::move(lens),lamps,light,false);
    return out.size()-1;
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
