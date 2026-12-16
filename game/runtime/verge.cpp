#include "game/runtime/verge.hpp"
#include "engine/settlement/paving_surface.hpp"
#include "game/runtime/foliage.hpp"
#include "game/runtime/nature_assets.hpp"
#include <algorithm>

namespace omg::city {
namespace {
using XY = glm::vec2;
using V = glm::vec3;
constexpr float pitch = Grid::pitch;
constexpr float margin = 4;
}
Verge::Verge(const Snapshot &s, const Mesh &paths, Mesh &ground, const Planting &plants)
    : side_(s.grid->side()), extent_(float(s.grid->extent())),
      clearance_(ground.vertices.size(),margin), canopy_(ground.vertices.size()) {
    // Conservative distance to projected triangle boxes. A ramp or a curved
    // intersection may extend beyond the edge's nominal swept centerline.
    auto visit = [&](XY lo, XY hi, auto apply) {
        auto first = glm::max(glm::ivec2(glm::ceil((lo+extent_-margin)/pitch)),glm::ivec2(0));
        auto last = glm::min(glm::ivec2(glm::floor((hi+extent_+margin)/pitch)),glm::ivec2(side_-1));
        for (int y=first.y; y<=last.y; ++y)
            for (int x=first.x; x<=last.x; ++x) {
                auto i = y*side_+x;
                auto p = XY(ground.vertices[i].position);
                apply(i,glm::distance(p,glm::clamp(p,lo,hi)));
            }
    };
    auto exclude = [&](unsigned i,float distance) { clearance_[i]=std::min(clearance_[i],distance); };
    for (auto mesh : {&s.pavement.sidewalks,&s.pavement.streets,&s.pavement.junctions,&paths}) {
        for (size_t j=0; j<mesh->indices.size(); j+=3) {
            auto point=[&](unsigned k){return XY(mesh->vertices[mesh->indices[j+k]].position);};
            visit(glm::min(point(0),glm::min(point(1),point(2))),
                  glm::max(point(0),glm::max(point(1),point(2))),exclude);
        }
    }
    for (const auto &b : s.buildings) {
        XY lo(b.footprint.front()), hi(lo);
        for (auto p : b.footprint) {
            lo=glm::min(lo,XY(p));
            hi=glm::max(hi,XY(p));
        }
        visit(lo,hi,exclude);
    }
    for (const auto &tree : plants.trees) {
        const XY center(tree.transform[3]);
        visit(center,center,[&](unsigned i, float d){
            canopy_[i]=std::max(canopy_[i],1.f-glm::smoothstep(.24f,2.86f,d));
        });
    }
    for (unsigned i=0; i<ground.vertices.size(); ++i) {
        auto &v=ground.vertices[i];
        clearance_[i]=std::min(clearance_[i],v.metalRough.x);
        v.uv=XY(v.position);
        const auto &soil=s.grid->at(i);
        const bool dry=soil.water<.05 && soil.river<.1 && soil.height>0;
        v.metalRough={std::max(0.f,clearance_[i]),float(Paving::meadow)};
        if (dry) {
            const float cover = .78f+.22f*float(soil.vegetation)-.29f*canopy_[i];
            // Preserve the crop-row, court and park colours from surfaceLots.
            V tint=V(1)+glm::clamp(1.35f*(v.albedo-landColor(soil)),V(-.46f),V(.55f));
            v.albedo = tint*cover*glm::mix(V(.86f,.96f,.72f),V(1.19f,1.05f,.95f),float(soil.soil));
        } else {
            clearance_[i]=-margin;
            v.metalRough.x=-margin;
        }
    }
}

void Verge::draw(Frame &frame, const Mesh &ground, Id seed) const {
    constexpr float range=31.f;
    const auto eye=frame.eyeWorld;
    const auto first=glm::max(glm::ivec2(glm::floor((XY(eye)+extent_-range)/pitch)),glm::ivec2(0));
    const auto last=glm::min(glm::ivec2(glm::floor((XY(eye)+extent_+range)/pitch)),glm::ivec2(side_-2));
    static const auto sedge=env::sedgeMesh();
    static const float radius=[] {
        float r=0;
        for (const auto &v : sedge->vertices)
            r=std::max(r,glm::length(XY(v.position.x,v.position.z)));
        return r;
    }();
    std::vector<glm::mat4> tufts;
    const auto &vertices=ground.vertices;
    for (int y=first.y; y<=last.y; ++y) for (int x=first.x; x<=last.x; ++x) {
        const auto i=y*side_+x;
        const auto a=vertices[i].position;
        if (glm::distance(a,eye)>range+3.f) continue;
        const unsigned corners[]{i,i+1,i+side_,i+side_+1};
        if (std::ranges::any_of(corners,[&](unsigned k){return clearance_[k]<0;})) continue;
        auto count=unsigned(14+38*canopy_[i]+16*(1-glm::smoothstep(.6f,4.f,clearance_[i])));
        auto state=derive(seed,553,i);
        auto random=[&] {
            state=derive(state,553);
            return float(state>>40)*0x1p-24f;
        };
        for (unsigned j=0; j<count; ++j) {
            const float u=random(), v=random(), size=.21f+.52f*random(), yaw=6.2831853f*random();
            // Grid triangulation is a-b-d, a-d-c. Use its diagonal for Z.
            auto p=a+std::min(u,v)*(vertices[i+side_+1].position-a)
                    +std::abs(u-v)*(vertices[i+(u>v?1:side_)].position-a);
            const float distance=glm::distance(p,eye);
            if (distance>=range) continue;
            // Distance to a closed set is 1-Lipschitz. One clear corner
            // suffices to certify the whole horizontal sweep of this tuft.
            if (std::ranges::none_of(corners,[&](unsigned k){
                    return clearance_[k] > size*radius + glm::distance(XY(p),XY(vertices[k].position));
                })) continue;
            V side(std::cos(yaw),std::sin(yaw),0);
            const float exposure = .5f + .18f*std::sin(p.x*1.2f + p.y*.7f) + .26f*canopy_[i];
            const auto height = size*exposure*(1-.97f*glm::smoothstep(20.f,range,distance));
            glm::mat4 model({side*size,0},{0,0,height,0},{side.y*size,-side.x*size,0,0},{p,1});
            if (intersectsFrustum(sedge->bounds,frame.viewProjection*model))
                tufts.push_back(model);
        }
    }
    if (!tufts.empty())
        env::Foliage::batch(frame.draws,sedge,std::move(tufts),true,frame.shadows);
}
} // namespace omg::city
