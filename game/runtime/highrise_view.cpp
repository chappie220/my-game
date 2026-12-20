#include "game/runtime/highrise_view.hpp"
#include "game/highrise/planet_office.hpp"
#include "game/runtime/surface_maps.hpp"
#include "engine/logging/log.hpp"
#include "engine/platform/filesystem.hpp"
#include "engine/renderer/reference_mesh.hpp"
#include "engine/settlement/furnishing.hpp"
#include "game/runtime/highrise_models.hpp"
#include "game/shop/scene.hpp"
#include "game/runtime/shop_models.hpp"
#include "game/runtime/home_hud_font.hpp"
#include "game/hillside/style.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <stdexcept>
#include <tuple>

namespace omg::highrise {
namespace {
constexpr glm::vec3 up{0,0,1};
glm::vec3 vector(Point p) { return {p.x,p.y,p.z}; }
glm::vec3 rotateShop(glm::vec3 p,int q) {
    for(int i=0;i<q;++i) p={-p.y,p.x,p.z};
    return p;
}
Scene makeScene(const RuntimeConfig &config,
                const std::optional<settlement::walkable::AssembledFacade> &front) {
    if(config.shop) return shop::generate(config.shopType=="store"?shop::Type::Store:shop::Type::Cafe,
        config.seed,assetPath("assets"),config.commercialWeights,int(config.shopFrontage)).scene;
    if(front && !config.mixedUse && config.highriseMode=="office")
        return planetOffice(int(config.highriseFloors),config.seed,assetPath("assets"),
                            config.commercialWeights,front->design);
    return generate(config.highriseMode=="office"?Mode::Office:Mode::Apartment,
                    int(config.highriseFloors),config.seed,assetPath("assets"),config.commercialWeights,config.mixedUse);
}
glm::mat4 pose(const Box &b) {
    return glm::rotate(glm::rotate(glm::translate(glm::mat4(1),vector(b.center)),
                                  float(b.yaw),up),float(b.pitch),glm::vec3{1,0,0});
}
glm::mat4 transform(const Box &b) { return glm::scale(pose(b),2.f*vector(b.half)); }
hillside::Surface finish(Mode mode,std::string_view tag) {
    using city::home::Finish;
    using Surface=hillside::Surface;
    const auto palette=hillside::StylePack::UrbanModern;
    const auto f=[](glm::vec3 rgb, Finish id,float rough){return Surface{rgb,city::home::finish(id,rough)};};
    if (tag=="spandrel") return f(mode==Mode::Office?glm::vec3{.091,.173,.22}:glm::vec3{.161,.146,.136},Finish::Brushed,.28f);
    if (tag=="curtain" || tag=="glazing") return f({.36,.64,.73},Finish::Glass,.16f);
    if (tag=="mixed_entry_sign") return f({.18,.115,.066},Finish::Lacquer,.49f);
    if (tag=="mixed_mail") return f({.25,.30,.28},Finish::Brushed,.48f);
    if (tag=="balcony_metal") return f({.045,.055,.065},Finish::Brushed,.32f);
    if (tag=="balcony_pane") return f({.30,.48,.56},Finish::Glass,.11f);
    if (tag=="shop_pane") return f({.79,.88,.89},Finish::Glass,.09f);
    if (tag=="shop_ink" || tag=="shop_cafe_sign") return f({.057,.184,.146},Finish::Lacquer,.43f);
    if (tag=="shop_sage" || tag=="shop_store_sign") return f({.062,.18,.232},Finish::Lacquer,.39f);
    if (tag=="shop_trim") return f({.225,.228,.208},Finish::Brushed,.35f);
    if (tag=="shop_masonry") return f({.79,.73,.61},Finish::Stone,.86f);
    if (tag=="shop_sill" || tag=="shop_canopy") return f({.337,.31,.259},Finish::Stone,.76f);
    if (tag=="shop_warm_ceiling") return f({.94,.87,.76},Finish::Plaster,.89f);
    if (tag=="shop_white_ceiling") return f({.89,.91,.92},Finish::Plaster,.92f);
    if (tag=="shop_terrazzo") return f({.73,.74,.69},Finish::Stone,.70f);
    if (tag=="shop_cafe_shade") return f({.22,.48,.37},Finish::Lacquer,.61f);
    if (tag=="shop_marking") return f({.94,.91,.83},Finish::Plaster,.89f);
    if (tag=="soffit") return f({.79,.77,.70},Finish::Plaster,.71f);
    if (tag=="stone") return f({.62,.51,.376},Finish::Stone,.40f);
    if (tag=="luminous") return f({.83,.90,.84},Finish::Luminous,.38f);
    if (tag=="exit") return f({.065,.71,.328},Finish::Luminous,.37f);
    if (tag=="sign" || tag=="lift") return f({.54,.56,.57},Finish::Brushed,.35f);
    if (tag=="button" || tag=="feature") return f({.57,.31,.094},Finish::Brass,.36f);
    if (tag=="entry_chrome") return f({.13,.15,.15},Finish::Brushed,.27f);
    if (tag=="road") return f({.098,.101,.108},Finish::Stone,.97f);
    if (tag=="pavement") return f({.42,.43,.41},Finish::Tile,.82f);
    if (tag=="extwall" && mode==Mode::Office) return f({.64,.66,.65},Finish::Stone,.59f);
    return hillside::surface(palette,tag);
}
Draw draw(std::shared_ptr<const Mesh> mesh, Material m, glm::mat4 model = glm::mat4(1)) {
    return {mesh,0,std::uint32_t(mesh->indices.size()),true,m.model!=Material::Model::Glass,model,m};
}
Material material(hillside::Surface s,bool transparent=false) {
    Material m;
    m.model=transparent?Material::Model::Glass:Material::Model::Interior;
    m.baseColor=s.color;
    return m;
}
std::shared_ptr<const Mesh> shellMesh(hillside::Surface surface,bool whiteUnderside=false) {
    const auto matte=city::home::finish(city::home::Finish::Plaster,.92f);
    auto mesh=std::make_shared<Mesh>(cubeMesh());
    for(auto &v:mesh->vertices) {
        v.uv.x+=10000.f; // request shared interior shader's metric world UVs
        v.metalRough=surface.metalRough;
        if(whiteUnderside) {
            if(v.normal.z<-.99f) {
                v.albedo={.86f,.87f,.88f};
                v.metalRough=matte;
            } else v.albedo=surface.color;
        }
    }
    return mesh;
}
// Only non-shadow-casting panes use this filter. Reject a transformed unit
// box only when all eight corners fall outside the same homogeneous clip
// plane. Keeping boxes that straddle the eye/near plane avoids a glass pop.
bool overlapsView(const glm::mat4 &viewProjection,const glm::mat4 &model) {
    const auto transform=viewProjection*model;
    unsigned reject=0x3f;
    for(float x : {-.5f,.5f}) for(float y : {-.5f,.5f}) for(float z : {-.5f,.5f}) {
        const auto c=transform*glm::vec4{x,y,z,1};
        const unsigned mask=unsigned(c.x < -c.w)       |
                           (unsigned(c.x >  c.w)<<1) |
                           (unsigned(c.y < -c.w)<<2) |
                           (unsigned(c.y >  c.w)<<3) |
                           (unsigned(c.z < 0.f)<<4)   |
                           (unsigned(c.z > c.w)<<5);
        reject &= mask;
        if(!reject) return true;
    }
    return false;
}
std::shared_ptr<const Mesh> lettering(std::u32string_view label,const Box &b) {
    auto mesh=std::make_shared<Mesh>();
    const auto cell=std::min(1.75*b.half.x/(6.*label.size()),1.41*b.half.z/7.);
    const double left=-3.*cell*label.size();
    for(std::size_t j=0;j<label.size();++j) {
        const auto glyph=city::home::hud::bitmap(label[j],7);
        for(int row=0;row<glyph.height;++row) {
            for(int col=0;col<glyph.width;) {
                if(!glyph.coverage[row*glyph.width+col]) { ++col; continue; }
                const int begin=col++;
                while(col<glyph.width && glyph.coverage[row*glyph.width+col]) ++col;
                appendQuad(*mesh,{left+(6.*j+(begin+col)*.5)*cell,-b.half.y-.0015,(3.-row)*cell},
                           {(col-begin)*cell,0,0},{0,0,cell},1.f);
            }
        }
    }
    for(auto &v:mesh->vertices)
        v.metalRough=city::home::finish(city::home::Finish::Lacquer,.35f);
    mesh->finalize();
    return mesh;
}
void hudLabel(Overlay &o,std::u32string_view label,int x,int y,int size) {
    const int unit=std::max(1,(size+3)/8);
    constexpr std::uint32_t color=0xf3faf2df;
    for(const auto ch:label) {
        const auto g=city::home::hud::bitmap(ch,size);
        if(ch!=U' ') {
            std::vector<std::uint32_t> pixels(g.coverage.size());
            std::ranges::transform(g.coverage,pixels.begin(),[&](auto v){return v?color:0;});
            o.patches.push_back({std::uint32_t(x),std::uint32_t(y),std::uint32_t(g.width),std::uint32_t(g.height),std::move(pixels)});
        }
        x+=6*unit;
    }
}
std::shared_ptr<Overlay> crosshair(int w,int h,int floor,std::u32string_view prompt) {
    auto overlay=std::make_shared<Overlay>();
    if(w>=7 && h>=7) {
        constexpr std::uint32_t c=0xc0f9f9f9;
        overlay->patches.push_back({std::uint32_t(w/2-3),std::uint32_t(h/2),7,1,std::vector<std::uint32_t>(7,c)});
        overlay->patches.push_back({std::uint32_t(w/2),std::uint32_t(h/2-3),1,7,std::vector<std::uint32_t>(7,c)});
    }
    if(w>=240 && h>=110) {
        std::u32string floorName=U"FLOOR ";
        floorName+=char32_t(U'1'+floor);
        const auto add=[&](std::u32string_view label,int atY) {
            if(label.empty()) return;
            const int width=int(label.size())*6+16;
            if(width+16>w) return;
            const int x=(w-width)/2;
            constexpr std::uint32_t veil=0x9019242b;
            overlay->patches.push_back({std::uint32_t(x),std::uint32_t(atY),std::uint32_t(width),21,
                                        std::vector<std::uint32_t>(std::size_t(width)*21,veil)});
            hudLabel(*overlay,label,x+8,atY+7,8);
        };
        add(floorName,16);
        add(prompt,h-44);
    }
    return overlay;
}
}
View::View(const RuntimeConfig &config, bool assembled,
           const std::optional<settlement::walkable::AssembledFacade> &front)
    : scene_(makeScene(config,front)),
      motion_(scene_,!config.mixedGuest), residentAccess_(!config.mixedGuest), cube_(shellMesh(finish(scene_.mode,"entry_chrome"))),
      visibleRooms_(scene_.rooms.size()) {
    // Keep transparent fitted shop panes and real interiors, but use the
    // same exterior map and metric courses as the streamed street shells.
    const auto wallTag=[&](std::string_view name) {
        if (front) {
            if (name=="extwall" || name=="shop_masonry") return 33+int(front->design.wall);
            if (name=="shop_sill" || name=="shop_canopy") return 33+int(front->design.podium);
            if (name=="spandrel" || name=="shop_trim" || name=="balcony_metal") return 42;
        }
        if(!assembled) return 0;
        if(name=="extwall" || name=="shop_masonry") return 17;
        if(name=="shop_sill" || name=="shop_canopy") return 18;
        return 0;
    };
    using Key=std::tuple<std::string,int,bool,bool>;
    using Transforms=std::vector<glm::mat4>;
    std::map<Key,std::shared_ptr<Transforms>> groups;
    std::map<std::pair<std::string,bool>,std::shared_ptr<const Mesh>> prototypes;
    for(std::size_t i=0;i<scene_.shell.size();++i) {
        const auto &b=scene_.shell[i];
        // A settlement owns the shared road plane and sidewalks. Omit the
        // standalone site meshes (including striping) from its building view.
        if (assembled && (b.material=="road" || b.material=="pavement" ||
            b.material=="path" || b.material=="shop_marking" ||
            (b.material=="stone" && b.center.z<0 && b.walkable) ||
            (b.material=="extwall" && b.center.z<0 && !b.walkable)))
            continue;
        const auto f=scene_.shellLevel.at(i);
        const bool facade=scene_.facade.at(i);
        const auto s=finish(scene_.mode,b.material);
        const bool shopSign=b.material=="shop_cafe_sign" || b.material=="shop_store_sign";
        const bool entrySign=b.material=="mixed_entry_sign";
        if(shopSign || entrySign || (b.material=="sign" && b.half.x>.65 && b.half.z>.05) || b.material=="exit") {
            auto plate=material(finish(scene_.mode,"entry_chrome"));
            if(b.material=="exit") plate.baseColor={.8f,1.f,.87f};
            if(shopSign) plate.baseColor=b.material=="shop_cafe_sign"?glm::vec3{.98,.88,.61}:glm::vec3{.98,.99,.94};
            if(entrySign) plate.baseColor={.98f,.89f,.71f};
            std::u32string_view label=entrySign?U"RESIDENCE ENTRY":b.material=="exit"?U"EXIT":b.material=="shop_cafe_sign"?U"OM CORNER CAFE":
                b.material=="shop_store_sign"?U"OM CORNER MARKET":scene_.mode==Mode::Office?U"OM PLAZA":U"OM RESIDENCE";
            if(front && b.material!="exit") {
                label=entrySign ? front->entry.text : b.material=="shop_cafe_sign" ? front->cafe.text :
                      b.material=="shop_store_sign" ? front->store.text : front->office.text;
                plate.baseColor={1.f,.94f,.81f};
            }
            opaque_.push_back({draw(lettering(label,b),plate,pose(b)),f,-1,facade});
        }
        // Level 1's slab covers the ground-level lobby: keep its warm
        // finish. Only the undersides of standard-floor ceilings change.
        const bool white=(b.material=="floor" && f>=2) ||
            (b.material=="roof" && std::abs(b.center.z-b.half.z-(altitude(scene_,scene_.floors)-.20))<1e-6);
        auto &mesh=prototypes[{b.material,white}];
        if(!mesh) {
            auto surface=s;
            if(auto tag=wallTag(b.material)) surface.metalRough={front ? -2.f : 0.f,tag};
            mesh=shellMesh(surface,white);
        }
        if(b.material=="glazing" || b.material=="curtain" || b.material=="glass" ||
           b.material=="shop_pane" || b.material=="balcony_pane") {
            glass_.push_back({draw(mesh,material(s,true),transform(b)),f,-1,facade});
        } else {
            auto &group=groups[{b.material,f,facade,white}];
            if(!group) group=std::make_shared<Transforms>();
            group->push_back(transform(b));
        }
    }
    for(const auto &[key,group]:groups) {
        const auto &[tag,f,facade,white]=key;
        auto paint=material(finish(scene_.mode,tag));
        if (front) {
            if (wallTag(tag)) paint=front->panel;
            if (tag=="shop_cafe_sign") paint.baseColor=front->cafe.color;
            if (tag=="shop_store_sign") paint.baseColor=front->store.color;
            if (tag=="mixed_entry_sign") paint.baseColor=front->entry.color;
            if (tag=="sign" && facade) paint.baseColor=front->office.color;
        } else if(wallTag(tag)) {
            auto color=paint.baseColor;
            paint=env::cladding();
            paint.baseColor=color;
        }
        if(white) paint.baseColor=glm::vec3{1.f};
        auto item=draw(prototypes.at({tag,white}),paint);
        item.instances=group;
        opaque_.push_back({std::move(item),f,-1,facade});
    }
    using AssetKey=std::tuple<std::string,double,double,double>;
    using PropKey=std::tuple<AssetKey,int,int>;
    std::map<AssetKey,std::shared_ptr<const Mesh>> meshes;
    std::map<PropKey,std::shared_ptr<Transforms>> propGroups;
    for(const auto &p:scene_.props) {
        const auto &h=p.box.half;
        AssetKey key{p.asset,h.x,h.y,h.z};
        auto &mesh=meshes[key];
        if(!mesh) mesh=std::make_shared<Mesh>(p.asset.starts_with("cafe_")?shop::cafeMesh(p):
            p.asset.starts_with("store_")?shop::storeMesh(p):fixtureMesh(p));
        auto &group=propGroups[{key,p.level,int(p.room)}];
        if(!group) group=std::make_shared<Transforms>();
        group->push_back(pose(p.box));
    }
    Material vertexColors; vertexColors.model=Material::Model::Interior;
    for(const auto &[key,group]:propGroups) {
        const auto &[asset,f,r]=key;
        auto item=draw(meshes.at(asset),vertexColors);
        item.instances=group;
        opaque_.push_back({std::move(item),f,r,false});
    }
    for(const auto p:scene_.lights) {
        int f=0;
        while (f+1<scene_.floors && p.z>=altitude(scene_,f+1)) ++f;
        const Room *room=nullptr;
        for(const auto &r:scene_.rooms) {
            if(r.level!=f || std::abs(p.x-r.center.x)>r.half.x || std::abs(p.y-r.center.y)>r.half.y)
                continue;
            if(!room || r.half.x*r.half.y<room->half.x*room->half.y) room=&r;
        }
        const auto roomWidth=room?room->half.x-std::abs(p.x-room->center.x):3.0;
        const auto roomDepth=room?room->half.y-std::abs(p.y-room->center.y):3.0;
        const auto size=glm::vec2{std::max(.55,roomWidth),std::max(.55,roomDepth)};
        const float range=std::clamp(2.0f*glm::length(size),3.9f,10.f);
        lights_.push_back({{vector(p),range},{1,.92f,.81f,6.f+range*1.1f},{1,0,0,-3},
                           {size.x,size.y,float(altitude(scene_,f)),float(p.z)+.13f}});
        lightFloors_.push_back(f);
    }
    const auto &view=config.shop?config.shopView:config.mixedUse?config.mixedView:config.highriseView;
    street_=scene_.mixedUse && view=="street";
    exterior_=street_ || view=="exterior" ||
        (view.empty() && !(config.shop?config.shopPlay:config.mixedUse?config.mixedPlay:config.highrisePlay));
    if(exterior_) {
        // Put the entrance and a side curtain wall in the same shot.
        if(street_) {
            eye_={.45f,-34.8f,1.60f};
            aim_={0.f,-10.8f,2.45f};
        } else if(config.mixedUse) {
            eye_={26.f,-44.f,18.f};
            aim_={0.f,-5.f,7.6f};
        } else if(config.shop) {
            eye_=rotateShop({7.20f,-16.6f,4.25f},scene_.shopFrontage);
            aim_=rotateShop({0.f,-3.05f,1.68f},scene_.shopFrontage);
        } else {
            eye_={35.f,-45.f,21.f};
            aim_={0.f,-2.f,float(altitude(scene_,scene_.floors)*.46)};
        }
    } else if(!view.empty()) {
        if(!motion_.travel(view))
            throw std::runtime_error("building traversal failed: "+view);
        const auto &s=motion_.stats();
        log(LogLevel::info,std::format("Highrise tour={} ticks={} walked_m={:.3f} climbed={} doors={} floor={}",
             view,s.ticks,s.pathLength,s.climbed,s.opened,motion_.floor()+1));
    }
    log(LogLevel::info,std::format("Highrise mode={} floors={} seed={} rooms={} units={} props={} residential_a={} residential_b={} commercial={} instance_batches={}",
        config.shop?config.shopType:config.mixedUse?std::string("mixed-use"):config.highriseMode,scene_.floors,scene_.seed,scene_.rooms.size(),scene_.units.size(),scene_.props.size(),
        scene_.callsA,scene_.callsB,scene_.callsCommercial,propGroups.size()));
}
void View::controls(const Window &window,const FrameTiming &timing) {
    if(exterior_ || window.headless()) return;
    const auto &keys=window.input();
    if(!keys.focused()) { intent_={}; motion_.stopPeering(); return; }
    const auto input=window.controls();
    auto down=[&](auto k){return keys.button(k).down;};
    auto tap=[&](auto k){return keys.button(k).pressed;};
    const auto drag=down(MouseButton::left)?keys.mouseMotion():Point2{};
    intent_.turn+=(int(down(Key::left))-int(down(Key::right)))*timing.variableDelta*1.93-drag.x*.0031;
    intent_.tilt+=(int(down(Key::up))-int(down(Key::down)))*timing.variableDelta*1.6-drag.y*.0031;
    intent_.move={input.sideways,input.forward};
    intent_.run=down(Key::leftShift)||down(Key::rightShift);
    intent_.use|=tap(Key::e);
    intent_.bolt|=tap(Key::f);
    intent_.lookThrough=down(MouseButton::right);
    for(unsigned i=0;i<timing.fixedSteps;++i) {
        auto step=intent_;
        step.turn/=timing.fixedSteps-i;
        step.tilt/=timing.fixedSteps-i;
        motion_.step(step,timing.fixedDelta);
        intent_.turn-=step.turn;
        intent_.tilt-=step.tilt;
        intent_.use=intent_.bolt=false;
    }
}
void View::camera(Frame &frame,float aspect,int width,int height) const {
    frame.setDepthPost(true);
    const auto eye=exterior_?eye_:vector(motion_.eye());
    const auto target=exterior_?aim_:eye+vector(motion_.facing());
    const bool peer=!exterior_ && motion_.peeking();
    frame.eyeWorld=eye;
    const float field=scene_.mixedUse?1.15f:scene_.shopFrontage>=0 && scene_.mode==Mode::Apartment?1.19f:1.07f;
    auto projection=glm::perspectiveRH_ZO(peer?1.95f:(street_?.88f:exterior_?.69f:field),aspect,peer?.015f:.052f,155.f);
    projection[1][1]*=-1.f;
    frame.viewProjection=projection*glm::lookAtRH(eye,target,up);
    frame.equidistantHalfAngle=peer?.97f:0.f;
    frame.exposure=exterior_?1.05f:1.19f;
    frame.sky={up,-1.f};
    frame.fog={.59f,.70f,.80f,0.f};
    frame.clear={.47f,.65f,.83f};
    const auto sun=glm::normalize(glm::vec3{-4.2f,-5.2f,7.4f});
    auto shadow=glm::orthoRH_ZO(-31.f,31.f,-31.f,31.f,.3f,100.f);
    shadow[1][1]*=-1.f;
    const auto center=float(scene_.shopFrontage<0?altitude(scene_,scene_.floors)*.44:1.58)*up;
    frame.light={sun,shadow*glm::lookAtRH(center+sun*49.f,center,up),{1.f,.93f,.84f},3.6f};
    std::u32string_view prompt;
    if(motion_.lift()>=0) prompt=U"E NEXT FLOOR / SHIFT-E PREVIOUS";
    else if(int i=motion_.target();i>=0) {
        const auto &p=scene_.portals.at(std::size_t(i));
        if(scene_.mixedUse && i==0 && motion_.feet().y<scene_.entry.y)
            prompt=residentAccess_?U"E RESIDENT ACCESS":U"RESIDENT ACCESS ONLY";
        else if(motion_.locked(i)) prompt=U"LOCKED";
        else if(p.kind==Kind::Apartment) prompt=U"E DOOR";
        else if(p.kind==Kind::Fire) prompt=U"E STAIR DOOR";
        else prompt=U"E DOOR";
    }
    frame.overlay=exterior_||peer?nullptr:crosshair(width,height,motion_.floor(),prompt);
}
void View::visibility() {
    std::ranges::fill(visibleRooms_,0);
    const auto position=motion_.feet();
    const int f=motion_.floor();
    for(const auto &r:scene_.rooms) {
        if(r.level!=f) continue;
        if(std::abs(position.x-r.center.x)<=r.half.x+.034 &&
           std::abs(position.y-r.center.y)<=r.half.y+.034)
            visibleRooms_[r.id]=1;
    }
    // No culling at unclassified hall boundaries. Only a definitely
    // closed opaque door may prevent a room from casting into the view.
    if(std::ranges::none_of(visibleRooms_,[](auto v){return v!=0;})) {
        for(const auto &r:scene_.rooms) if(r.level==f) visibleRooms_[r.id]=1;
        return;
    }
    bool changed=true;
    while(changed) {
        changed=false;
        const auto isCommon=[&](const Room &r) {
            return r.level==f && (r.role==Role::Corridor || r.role==Role::Lounge);
        };
        if(std::ranges::any_of(scene_.rooms,[&](const Room &r){return isCommon(r) && visibleRooms_[r.id];}))
            for(const auto &r:scene_.rooms)
                if(isCommon(r) && !visibleRooms_[r.id]) { visibleRooms_[r.id]=1; changed=true; }
        for(std::size_t i=0;i<scene_.portals.size();++i) {
            const auto &p=scene_.portals[i];
            if(p.level!=f || p.from<0 || p.to<0) continue;
            if(p.kind!=Kind::Office && motion_.open(i)<.025) continue;
            if(visibleRooms_[p.from]!=visibleRooms_[p.to]) {
                visibleRooms_[p.from]=visibleRooms_[p.to]=1;
                changed=true;
            }
        }
    }
    // Office partitions and curtain walls can admit sight across rooms
    // without an aperture, so keep that floor's glazing-connected rooms.
    if(scene_.mode==Mode::Office || f==0)
        for(const auto &r:scene_.rooms) if(r.level==f) visibleRooms_[r.id]=1;
}
void View::render(Frame &frame, bool exterior) {
    frame.draws.clear();
    const int f=motion_.floor();
    const auto band=[&](const Batch &b) {
        if(b.room>=0) {
            if(!exterior) return bool(visibleRooms_.at(b.room));
            const auto &r=scene_.rooms.at(b.room);
            return b.floor==0 || r.center.y<0 || r.center.x>0;
        }
        return b.facade || b.floor<0 || (exterior ? b.floor==0 : std::abs(b.floor-f)<=1);
    };
    std::size_t visibleProps=0;
    for(const auto &b:opaque_) if(band(b)) {
        frame.draws.push_back(b.draw);
        if(b.room>=0) visibleProps+=b.draw.instances->size();
    }
    if(firstFrame_) {
        log(LogLevel::info,std::format("Highrise visibility floor={} visible_props={} total_props={}",
            f+1,visibleProps,scene_.props.size()));
        firstFrame_=false;
    }
    const auto paneVisible=[&](const Batch &b) {
        return band(b) && overlapsView(frame.viewProjection,b.draw.model);
    };
    std::vector<const Draw *> ordered;
    for(const auto &b:glass_) if(paneVisible(b)) ordered.push_back(&b.draw);
    std::vector<Draw> leafGlass;
    leafGlass.reserve(scene_.portals.size()+1);
    const auto glazing=material(finish(scene_.mode,scene_.shopFrontage<0?"glazing":"shop_pane"),true);
    for(std::size_t i=0;i<scene_.portals.size();++i) {
        const auto &p=scene_.portals[i];
        if(exterior?p.level!=0:std::abs(p.level-f)>1) continue;
        const bool glass=p.kind==Kind::Entrance || p.kind==Kind::Office;
        auto paint=material(finish(scene_.mode,glass?"entry_chrome":p.kind==Kind::Fire?"spandrel":"door"));
        for(unsigned l=0;l<(p.kind==Kind::Entrance?2u:1u);++l) {
            const auto leaf=motion_.leaf(i,l!=0);
            const glm::vec3 x{std::cos(leaf.yaw),std::sin(leaf.yaw),0}, y=glm::cross(up,x);
            const auto part=[&](glm::vec3 offset,Point half,Material m) {
                auto b=leaf;
                auto c=vector(b.center)+offset;
                b.center={c.x,c.y,c.z};
                b.half=half;
                frame.draws.push_back(draw(cube_,m,transform(b)));
            };
            if(glass) {
                auto pane=leaf;
                pane.half.x-=.044;
                pane.half.z-=.045;
                pane.half.y*=.39;
                leafGlass.push_back(draw(cube_,glazing,transform(pane)));
                for(float sign : {-1.f,1.f}) {
                    part(sign*float(leaf.half.x-.02)*x,{.020,leaf.half.y,leaf.half.z},paint);
                    part(sign*float(leaf.half.z-.02)*up,{leaf.half.x-.041,leaf.half.y,.02},paint);
                }
            } else {
                frame.draws.push_back(draw(cube_,paint,transform(leaf)));
                if(p.kind==Kind::Apartment)
                    for (float sign : {-1.f,1.f})
                        part(sign*float(leaf.half.y+.004)*y+.49f*up,{.012,.004,.012},
                             material(finish(scene_.mode,"feature")));
            }
            const auto a=x*float(-.78*motion_.hingeSign(i,l!=0)*leaf.half.x);
            for(float s : {-1.f,1.f})
                part(a+s*float(leaf.half.y+.039)*y+float(1.02-leaf.half.z)*up,
                     glass?Point{.015,.019,.22}:Point{.061,.024,.013},
                     material(finish(scene_.mode,glass?"sign":"feature")));
        }
    }
    for(const auto &p:leafGlass) if(overlapsView(frame.viewProjection,p.model)) ordered.push_back(&p);
    std::ranges::stable_sort(ordered,std::greater<>{},[&](const Draw *d){
        const auto delta=glm::vec3(d->model[3])-frame.eyeWorld;
        return glm::dot(delta,delta);
    });
    for(const auto *d:ordered) frame.draws.push_back(*d);
    frame.lights.clear();
    frame.volumes.clear();
    std::vector<std::size_t> nearest;
    for(std::size_t i=0;i<lights_.size();++i) if(lightFloors_[i]==(exterior?0:f)) nearest.push_back(i);
    std::ranges::sort(nearest,std::less<>{},[&](auto i) {
        const auto delta=glm::vec3(lights_[i].positionRange)-frame.eyeWorld;
        return glm::dot(delta,delta);
    });
    for(std::size_t i=0;i<std::min(std::size_t(16),nearest.size());++i) {
        frame.lights.push_back(lights_[nearest[i]]);
        frame.volumes.emplace_back();
    }
    frame.visible=unsigned(frame.draws.size());
    frame.culled=unsigned(opaque_.size()+glass_.size()-
        std::ranges::count_if(opaque_,band)-std::ranges::count_if(glass_,paneVisible));
}
void View::appendTo(Frame &frame,const glm::mat4 &placement,bool inside) {
    auto &local=appended_;
    local.eyeWorld=glm::vec3(glm::inverse(placement)*glm::vec4(frame.eyeWorld,1.f));
    local.viewProjection=frame.viewProjection*placement;
    if(inside) visibility();
    render(local,!inside);
    for(auto &d:local.draws) {
        // GPU instance matrices are relative to the batch model.
        d.model=placement*d.model;
        frame.draws.push_back(std::move(d));
    }
    frame.culled+=local.culled;
    const float power=inside ? 1.f : frame.atmosphere.weatherMotion.w;
    if(power>0.f) {
        if(frame.volumes.empty()) frame.volumes.resize(frame.lights.size());
        // Share the outdoor budget among neighbouring shop fronts.
        const auto limit=inside ? 16u : std::min<std::size_t>(16,frame.lights.size()+4);
        for(auto l:local.lights) {
            if(frame.lights.size()>=limit) break;
            l.colorIntensity.w*=power;
            if(!inside) l.colorIntensity*=glm::vec4(1.f,.76f,.51f,1.f);
            auto at=placement*glm::vec4(glm::vec3(l.positionRange),1.f);
            l.positionRange={glm::vec3(at),l.positionRange.w};
            const glm::mat3 basis(placement);
            l.directionOuter={basis*glm::vec3(l.directionOuter),l.directionOuter.w};
            auto rotated=glm::abs(basis[0])*l.params.x+glm::abs(basis[1])*l.params.y;
            l.params={rotated.x,rotated.y,l.params.z+placement[3].z,l.params.w+placement[3].z};
            frame.lights.push_back(l);
            frame.volumes.emplace_back();
        }
    }
    frame.visible=static_cast<unsigned>(frame.draws.size());
}
void View::update(Frame &frame,const Window &window,const FrameTiming &timing,float aspect) {
    controls(window,timing);
    const auto [w,h]=window.pixels();
    camera(frame,aspect,w,h);
    if(!exterior_) visibility();
    render(frame,exterior_);
}
}
