#include "game/xiangzhou/presentation.hpp"
#include "game/runtime/home_hud_font.hpp"
#include <cctype>

namespace omg::xiangzhou {
namespace {
glm::vec3 vec(std::array<float,3> v){return {v[0],v[1],v[2]};}
void vertex(Mesh& m,glm::vec3 p,glm::vec3 n,glm::vec3 color){
    const auto tangent=glm::normalize(glm::cross(std::abs(n.z)>.85f?glm::vec3(0,1,0):glm::vec3(0,0,1),n));
    m.vertices.push_back({p,n,color,{},{p.x,p.y},{tangent,1.f}});
}
void tri(Mesh& m,glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 color){
    const auto n=glm::normalize(glm::cross(b-a,c-a));
    for(auto point:{a,b,c}){
        m.indices.push_back(static_cast<std::uint32_t>(m.vertices.size()));
        vertex(m,point,n,color);
    }
}
}
std::shared_ptr<const Mesh> avatar(const character::Profile& p,character::Pose pose){
    const auto source=character::mesh(p,pose);
    auto mesh=std::make_shared<Mesh>();
    mesh->vertices.reserve(source.vertices.size());
    mesh->indices=source.indices;
    for(const auto& v:source.vertices) vertex(*mesh,vec(v.position),vec(v.normal),vec(v.color));
    mesh->finalize();
    return mesh;
}
CarMeshes car(vehicles::Model model){
    auto body=std::make_shared<Mesh>(),glass=std::make_shared<Mesh>();
    vehicles::mesh(model,[&](auto a,auto b,auto c,auto rgb){
        tri(rgb.glazing?*glass:*body,{a.x,a.y,a.z},{b.x,b.y,b.z},{c.x,c.y,c.z},{rgb.r,rgb.g,rgb.b});
    });
    body->finalize();
    glass->finalize();
    return {body,glass};
}
std::shared_ptr<const Mesh> coast(const settlement::walkable::XiangzhouSite& s){
    auto mesh=std::make_shared<Mesh>();
    // Boundaries align with the playable base fill. Do not double-cover
    // sidewalks, plots, or the R2 apron with the surrounding survey mesh.
    const auto axis=[&](int count,double start,double lo,double hi){
        std::vector<double> out{lo,hi};
        for(int i=0;i<count;++i) out.push_back(start+s.step*i);
        std::ranges::sort(out);
        out.erase(std::unique(out.begin(),out.end()),out.end());
        return out;
    };
    const auto xs=axis(s.nx,s.minX,-66.,85.), ys=axis(s.ny,s.minY,-47.,47.);
    const auto point=[&](double x,double y){return glm::vec3(x,y,s.outsideHeight(x,y));};
    for(std::size_t j=1;j<ys.size();++j) for(std::size_t i=1;i<xs.size();++i){
        const auto x=(xs[i]+xs[i-1])*.5,y=(ys[j]+ys[j-1])*.5;
        if(x> -66.&&x<85.&&y> -47.&&y<47.) continue;
        const auto a=point(xs[i-1],ys[j-1]),b=point(xs[i],ys[j-1]),c=point(xs[i],ys[j]),d=point(xs[i-1],ys[j]);
        const auto water=s.surveyedWater(x,y);
        const float w=std::clamp((water-.045f)*4.2f,0.f,1.f);
        const auto color=glm::mix(glm::vec3(.30f,.40f,.24f),glm::vec3(.085f,.29f,.37f),w);
        tri(*mesh,a,b,c,color);tri(*mesh,a,c,d,color);
    }
    mesh->finalize();
    return mesh;
}
std::shared_ptr<Overlay> panel(unsigned width,unsigned height,std::span<const std::string> lines,
                               std::span<const std::string> secondary,bool menu){
    auto overlay=std::make_shared<Overlay>();
    if(width<150 || height<64) return overlay;
    const unsigned scale=width>=1000 && height>=580 ? 2u:1u;
    auto emit=[&](unsigned y,std::span<const std::string> content){
        if(content.empty()||height<=y+12) return;
        const unsigned w=std::min(width-28,std::max(menu?255u:155u,
            26u+6u*scale*static_cast<unsigned>(std::ranges::max(content,{},&std::string::size).size())));
        const unsigned h=std::min(height-y-8,static_cast<unsigned>(content.size())*(7*scale+8)+14);
        Overlay::Patch patch{14,y,w,h,std::vector<std::uint32_t>(std::size_t(w)*h,0xe31b1811)};
        for(unsigned j=0;j<h;++j) for(unsigned i=0;i<2;++i) patch.pixels[j*w+i]=0xffa3ca59;
        for(std::size_t row=0;row<content.size();++row){
            unsigned x=12, yy=8+unsigned(row)*(7*scale+8);
            if(yy+7*scale>h) break;
            const auto color=row==0?0xffbdf0ae:0xffefe9d8;
            for(unsigned char ch:content[row]){
                if(x+5*scale>w) break;
                const auto g=city::home::hud::bitmap(static_cast<char32_t>(std::toupper(ch)),static_cast<int>(7*scale));
                for(int j=0;j<g.height;++j) for(int i=0;i<g.width;++i)
                    if(g.coverage[j*g.width+i]) patch.pixels[(yy+j)*w+x+i]=color;
                x+=g.advance;
            }
        }
        overlay->patches.push_back(std::move(patch));
    };
    emit(14,lines);
    if(!secondary.empty()){
        const auto h=static_cast<unsigned>(secondary.size())*(7*scale+8)+32;
        emit(height>h?height-h:14,secondary);
    }
    return overlay;
}
}
