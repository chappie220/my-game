#include "game/xiangzhou/presentation.hpp"
#include "game/runtime/home_hud_font.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>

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
AvatarMeshes avatar(const character::Profile& p,character::Pose pose){
    const auto source=character::mesh(p,pose);
    std::array<std::shared_ptr<Mesh>,5> parts;
    std::array<std::size_t,5> counts{};
    for(const auto& v:source.vertices) ++counts[unsigned(v.material)];
    for(unsigned i=0;i<parts.size();++i) if(counts[i]){
        parts[i]=std::make_shared<Mesh>();
        parts[i]->vertices.reserve(counts[i]);
        parts[i]->indices.reserve(6*counts[i]);
    }
    std::vector<std::uint32_t> local;
    local.reserve(source.vertices.size());
    for(const auto& v:source.vertices){
        auto& part=*parts[unsigned(v.material)];
        local.push_back(static_cast<std::uint32_t>(part.vertices.size()));
        // Tags 4..8 are local to the standard mesh shader. Keep the GPU layout unchanged.
        const auto n=vec(v.normal), t=vec(v.tangent);
        const auto tangent=glm::normalize(t-n*glm::dot(n,t));
        part.vertices.push_back({vec(v.position),n,vec(v.color),
            {v.surface_param,4.f+unsigned(v.material)},{v.uv[0],v.uv[1]},{tangent,1.f}});
    }
    for(std::size_t i=0;i<source.indices.size();i+=3){
        const auto group=source.vertices[source.indices[i]].material;
        auto& indices=parts[unsigned(group)]->indices;
        for(unsigned j=0;j<3;++j){
            const auto index=source.indices[i+j];
            assert(source.vertices[index].material==group);
            indices.push_back(local[index]);
        }
    }
    for(auto& part:parts) if(part) part->finalize();
    return {parts[0],parts[1],parts[2],parts[3],parts[4]};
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
namespace {
using Font=city::home::hud::Font;
using Color=std::uint32_t;
// Overlay patches hold straight-alpha sRGB with red in the low byte.
constexpr Color graphite=0xed191614, ink=0xfff4f3f1, muted=0xffb9b3ac;
constexpr Color accent=0xff98cdf5, track=0xff524c47;
struct Canvas {
    Font& font;
    Overlay::Patch patch;
    Canvas(Font& f,int x,int y,int w,int h)
        :font(f),patch{unsigned(x),unsigned(y),unsigned(w),unsigned(h),
                       std::vector<Color>(std::size_t(w)*h,graphite)} {}
    void pixel(int x,int y,Color color,unsigned alpha){
        if(unsigned(x)>=patch.width || unsigned(y)>=patch.height || !alpha) return;
        auto& dst=patch.pixels[std::size_t(y)*patch.width+x];
        const unsigned behind=((dst>>24)*(255-alpha)+127)/255;
        const unsigned total=alpha+behind;
        auto channel=[&](int shift){
            return ((((color>>shift)&255)*alpha+((dst>>shift)&255)*behind+total/2)/total)<<shift;
        };
        dst=channel(0)|channel(8)|channel(16)|(total<<24);
    }
    void line(int x,int end,int y,Color color,int thickness=1){
        for(int j=0;j<thickness;++j) for(int i=x;i<end;++i) pixel(i,y+j,color,255);
    }
    void disc(int x,int y,int radius,Color color){
        for(int j=-radius;j<=radius;++j) for(int i=-radius;i<=radius;++i){
            float a=std::clamp(radius+.5f-std::hypot(float(i),float(j)),0.f,1.f);
            pixel(x+i,y+j,color,unsigned(a*255+.5f));
        }
    }
    int measure(std::string_view value,int size){
        int w=0;
        for(unsigned char c:value) w+=font.get(c,size).advance;
        return w;
    }
    void text(int x,int y,std::string_view value,int size,Color color,bool right=false){
        if(right) x-=measure(value,size);
        for(unsigned char c:value){
            const auto& g=font.get(c,size);
            for(int j=0;j<g.height;++j) for(int i=0;i<g.width;++i)
                pixel(x+g.left+i,y-g.top+j,color,g.coverage[j*g.width+i]);
            x+=g.advance;
        }
    }
};
}
std::shared_ptr<Overlay> panel(Font& font,unsigned width,unsigned height,std::span<const std::string> lines,
                               std::span<const std::string> secondary){
    auto overlay=std::make_shared<Overlay>();
    if(width<150 || height<64) return overlay;
    const int size=std::clamp(int(height)/46,11,20), step=size+8;
    auto emit=[&](std::span<const std::string> content,bool bottom){
        if(content.empty()) return;
        int w=155;
        for(const auto& row:content) w=std::max(w,32+font.width(std::u32string(row.begin(),row.end()),size));
        const int h=std::min(int(height)-28,int(content.size())*step+16);
        Canvas c(font,14,bottom?int(height)-14-h:14,std::min(int(width)-28,w),h);
        for(unsigned i=0;i<content.size();++i)
            c.text(16,8+step/2+int(i)*step,content[i],size,i==0?accent:ink);
        overlay->patches.push_back(std::move(c.patch));
    };
    emit(lines,false);
    emit(secondary,true);
    return overlay;
}
std::shared_ptr<Overlay> creatorPanel(Font& font,unsigned width,unsigned height,
                                      const character::Profile& draft,character::Field selected,
                                      std::string_view camera){
    auto overlay=std::make_shared<Overlay>();
    if(width<240 || height<200) return overlay;
    const float scale=std::min({height/720.f,width/890.f,1.65f});
    const auto px=[&](int n){return int(std::lround(n*scale));};
    const int margin=px(24),w=px(358),h=int(height)-2*margin;
    Canvas c(font,margin,margin,w,h);
    const int l=px(24), r=w-l, normal=px(17);
    // Bitmap glyphs scale in whole steps. Fit the actual advances of the
    // selected face, including the longest shortcut and tab.
    int small=px(14);
    while(small>7 && (c.measure("Enter  Save   C  Exit",small)>r-l-px(156) ||
                      c.measure("Features",small)>px(94))) --small;
    c.line(l,l+px(25),px(29),accent,px(2));
    c.text(l+px(36),px(29),"CHARACTER",small,accent);
    c.text(r,px(29),camera,small,muted,true);
    const auto active=character::category(selected);
    c.text(l,px(71),character::category_label(active),px(30),ink);
    constexpr std::array tabs{"Face","Features","Hair","Body"};
    c.line(l,r,px(128),track);
    for(unsigned i=0;i<tabs.size();++i){
        const int x=l+px(std::array{0,73,181,255}[i]);
        const bool on=i==unsigned(active);
        c.text(x,px(108),tabs[i],small,on?accent:muted);
        if(on) c.line(x,x+px(i==1?65:42),px(127),accent,px(3));
    }
    int y=px(161);
    for(unsigned i=0;i<draft.values.size();++i){
        const auto field=static_cast<character::Field>(i);
        if(character::category(field)!=active) continue;
        const bool on=field==selected;
        const int value=draft.values[i],lo=character::minimum(field),hi=character::maximum(field);
        if(on) c.disc(l-px(12),y,px(3),accent);
        const auto label=character::label(field);
        const auto readout=character::value_label(field,value);
        int size=normal;
        while(size>7 && c.measure(label,size)+c.measure(readout,size)>r-l-px(12)) --size;
        c.text(l,y,label,size,on?accent:ink);
        c.text(r,y,readout,size,on?accent:muted,true);
        const int rail=y+px(21),x=l+(r-l)*(value-lo)/(hi-lo);
        c.line(l,r,rail,track,px(2));
        c.line(l,x,rail,on?accent:muted,px(2));
        if(lo<0) c.line((l+r)/2,(l+r)/2+1,rail-px(3),muted,px(8));
        c.disc(x,rail+1,px(on?6:4),on?accent:ink);
        if(on) c.disc(x,rail+1,px(2),graphite);
        y+=px(49);
    }
    c.line(l,r,h-px(124),track);
    constexpr std::array shortcuts{"Tab  Category","V  Camera","W/S  Select","A/D  Adjust",
        "Drag  Rotate","Wheel  Zoom","Up/Down  Pan","R  Randomize","Backspace  Reset","Enter  Save   C  Exit"};
    constexpr std::array shortHints{"Tab Category","V Camera","W/S Select","A/D Adjust",
        "Drag Rotate","Wheel Zoom","Arrows Pan","R Random","Bksp Reset","Enter Save"};
    const bool compact=c.measure(shortcuts.back(),small)>r-l-px(156);
    for(unsigned i=0;i<shortcuts.size();++i){
        const auto hint=compact?shortHints[i]:shortcuts[i];
        c.text(l+px(156*int(i%2)),h-px(102-21*int(i/2)),hint,small,i>=8?ink:muted);
    }
    overlay->patches.push_back(std::move(c.patch));
    return overlay;
}
}
