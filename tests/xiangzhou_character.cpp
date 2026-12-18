#include "game/character/creator.hpp"
#include "engine/resources/gltf_character.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <set>
#include <source_location>

using namespace omg::character;
namespace {
using Parts = std::vector<Part>;
void check(bool ok,std::source_location where=std::source_location::current()){
    if(!ok){
        std::cerr<<"Character invariant failed on line "<<where.line()<<'\n';
        std::exit(1);
    }
}
using Vec=glm::dvec3;
struct Triangle {
    std::array<Vec,3> p;
    Vec lo,hi;
    bool hand;
};

// Separating-axis test for non-adjacent hand triangles. Use double precision
// for the small gaps between fingertips.
bool overlap(const Triangle& a,const Triangle& b) {
    for(auto p:a.p) for(auto q:b.p) if(p==q) return false;
    auto separated=[&](Vec axis) {
        auto project=[&](const auto& t) {
            return Vec(glm::dot(axis,t.p[0]),glm::dot(axis,t.p[1]),glm::dot(axis,t.p[2]));
        };
        auto u=project(a),v=project(b);
        return std::min({u.x,u.y,u.z})>std::max({v.x,v.y,v.z}) ||
               std::min({v.x,v.y,v.z})>std::max({u.x,u.y,u.z});
    };
    for(const auto& face:{a.p,b.p})
        if(separated(glm::cross(face[1]-face[0],face[2]-face[0]))) return false;
    for(unsigned i=0;i<3;++i) for(unsigned j=0;j<3;++j)
        if(separated(glm::cross(a.p[(i+1)%3]-a.p[i],b.p[(j+1)%3]-b.p[j]))) return false;
    return true;
}
double checkHandsAndMeasureSpan(const omg::GltfPrimitive& skin,const Parts& posed) {
    auto it=std::ranges::find(posed,"skin",&Part::group);
    check(it!=posed.end());
    const auto& vertices=it->mesh.vertices;
    check(vertices.size()==skin.vertices.size() && skin.jointCount==45);
    Vec lo(std::numeric_limits<double>::max()),hi(-lo);
    std::array<Vec,45> centroids{};
    std::array<unsigned,45> count{};
    for(unsigned i=0;i<vertices.size();++i) {
        const auto& v=vertices[i];
        check(v.position==vertices[skin.weld[i]].position);
        // The baker sorts influences by decreasing weight.
        const unsigned joint=skin.joints[i][0];
        if(joint<13) continue;
        const Vec p(v.position);
        lo=glm::min(lo,p);
        hi=glm::max(hi,p);
        centroids[joint]+=p;
        ++count[joint];
    }
    for(unsigned j=13;j<45;++j) {
        check(count[j]>0);
        centroids[j]/=count[j];
    }
    for(unsigned wrist:{13u,29u}) {
        for(unsigned f=wrist+4;f<wrist+16;f+=3) {
            auto u=glm::normalize(centroids[f]-centroids[wrist]);
            auto v=glm::normalize(centroids[f+2]-centroids[f+1]);
            // Distal pads turn into the palm by 30-85 degrees. A rigid
            // forearm transform preserves the straight bind-pose digits.
            const double cosine=glm::dot(u,v);
            check(cosine<.866 && cosine>.087);
        }
    }
    std::vector<Triangle> faces;
    for(const auto& part:posed) {
        const auto& m=part.mesh;
        for(unsigned k=0;k<m.indices.size();k+=3) {
            Triangle f{};
            for(unsigned j=0;j<3;++j) {
                const auto id=m.indices[k+j];
                f.p[j]=m.vertices[id].position;
                f.hand|=part.group=="skin" && skin.joints[id][0]>=13;
            }
            f.lo=glm::min(f.p[0],glm::min(f.p[1],f.p[2]));
            f.hi=glm::max(f.p[0],glm::max(f.p[1],f.p[2]));
            if(glm::any(glm::greaterThan(f.lo,hi)) || glm::any(glm::greaterThan(lo,f.hi))) continue;
            faces.push_back(f);
        }
    }
    std::ranges::sort(faces,{},[](const Triangle& t){return t.lo.z;});
    for(auto i=faces.begin();i!=faces.end();++i)
        for(auto j=i+1;j!=faces.end() && j->lo.z<=i->hi.z;++j) {
            if(!(i->hand||j->hand)) continue;
            if(glm::any(glm::greaterThan(i->lo,j->hi)) || glm::any(glm::greaterThan(j->lo,i->hi))) continue;
            check(!overlap(*i,*j));
        }
    return std::abs(centroids[13].x-centroids[29].x);
}

void verifyHands(const Parts& rest) {
    // Keep only the skin primitive while checking geometry of posed models.
    auto skin=[]{
        auto asset=omg::loadGltfCharacter(OMG_TEST_CHARACTER_GLB);
        auto it=std::ranges::find(asset.primitives,"skin",&omg::GltfPrimitive::group);
        check(it!=asset.primitives.end());
        return std::move(*it);
    }();
    // On the neutral adult the wrist regions should hang near the hips.
    const double span=checkHandsAndMeasureSpan(skin,rest);
    check(span>.45 && span<.55);
    checkHandsAndMeasureSpan(skin,mesh({},{1.5707963f,1.f,false}));
    checkHandsAndMeasureSpan(skin,mesh({},{0,0,true}));
    Profile narrow;
    for(auto f:{Field::shoulders,Field::height,Field::gender}) adjust(narrow,f,-10);
    adjust(narrow,Field::build,10);
    checkHandsAndMeasureSpan(skin,mesh(narrow));
    checkHandsAndMeasureSpan(skin,mesh(narrow,{1.5707963f,1.f,false}));
}

void checkMap(const std::shared_ptr<const omg::TextureImage>& map,unsigned side,bool srgb){
    check(map && map->width==side && map->height==side && map->clamp && map->srgb==srgb);
}
std::size_t validate(const Parts& parts,Pose pose){
    std::array<unsigned,5> groups{};
    std::array<unsigned,2> eyes{},wet{},shaded{};
    unsigned cutouts=0;
    std::size_t triangles=0;
    glm::vec3 lo(std::numeric_limits<float>::max()), hi(-lo);
    for(const auto& part:parts){
        check(!part.group.empty() && part.surfaceTag>=4 && part.surfaceTag<=8);
        ++groups[part.surfaceTag-4];
        const auto& m=part.mesh;
        const auto& material=part.material;
        material.validate();
        if(part.surfaceTag==4){
            checkMap(material.albedoMap,2048,true);
            checkMap(material.normalMap,2048,false);
            checkMap(material.ormMap,2048,false);
            for (const auto& map : {material.albedoMap,material.normalMap,material.ormMap})
                check(map->floating() && map->bytes().size()==2048u*2048*16);
        }
        if(part.surfaceTag==5) checkMap(material.albedoMap,1024,true);
        if(part.surfaceTag==6 && material.alphaCutoff>0){
            checkMap(material.albedoMap,1024,true);
            ++cutouts;
        }
        check(!m.vertices.empty() && !m.indices.empty() && m.indices.size()%3==0);
        triangles+=m.indices.size()/3;
        for(const auto& v:m.vertices){
            const auto tangent=glm::vec3(v.tangent);
            check(std::isfinite(glm::length(v.position)) && std::isfinite(glm::length(v.uv)));
            for(int i=0;i<3;++i) check(v.albedo[i]>=0 && v.albedo[i]<=1);
            check(std::abs(glm::length(tangent)-1)<1e-5f && std::abs(v.tangent.w)==1);
            check(std::abs(glm::dot(tangent,v.normal))<1e-5f);
            check(std::abs(glm::length(v.normal)-1)<1e-5f);
            lo=glm::min(lo,v.position);
            hi=glm::max(hi,v.position);
            if(part.group=="hair0") check(v.metalRough.x>=6.f && v.metalRough.x<=7.f);
            if(part.surfaceTag==5){
                check(std::abs(v.position.x)<.08f);
                const auto side=v.position.x>0;
                if(part.group=="tearline"){
                    check(v.metalRough.x<0.f);
                    ++wet[side];
                } else if(part.group=="eye_occlusion"){
                    check(v.metalRough.x>=0.f && v.metalRough.x<1.f);
                    if(v.metalRough.x>.1f) ++shaded[side];
                } else ++eyes[side];
            }
        }
        for(auto index:m.indices) check(index<m.vertices.size());
        for(std::size_t i=0;i<m.indices.size();i+=3){
            const auto a=m.vertices[m.indices[i]].position;
            const auto b=m.vertices[m.indices[i+1]].position;
            const auto c=m.vertices[m.indices[i+2]].position;
            check(glm::length(glm::cross(b-a,c-a))>0);
        }
    }
    check(triangles>=30000 && triangles<=200000);
    for(auto n:groups) check(n>0);
    check(cutouts>=2 && eyes[0]>100 && eyes[1]>100);
    for(unsigned side:{0u,1u}) check(wet[side]>=250 && shaded[side]>20);
    check(hi.x-lo.x>.35f && hi.x-lo.x<1.0f);
    const float height=hi.z-lo.z;
    if(pose.seated) check(height>.85f && height<1.55f);
    else{
        check(height>1.35f && height<2.15f);
        if(pose.gait_weight==0) check(std::abs(lo.z)<.01f);
    }
    return triangles;
}
bool equal(const Parts& a,const Parts& b){
    if(a.size()!=b.size()) return false;
    for(std::size_t i=0;i<a.size();++i){
        const auto& left=a[i];
        const auto& right=b[i];
        if(left.group!=right.group || left.surfaceTag!=right.surfaceTag ||
           left.material.baseColor!=right.material.baseColor ||
           left.mesh.indices!=right.mesh.indices || left.mesh.vertices.size()!=right.mesh.vertices.size())
            return false;
        for(std::size_t j=0;j<left.mesh.vertices.size();++j){
            const auto& x=left.mesh.vertices[j];
            const auto& y=right.mesh.vertices[j];
            if(x.position!=y.position || x.normal!=y.normal || x.albedo!=y.albedo ||
               x.uv!=y.uv || x.metalRough!=y.metalRough || x.tangent!=y.tangent)
                return false;
        }
    }
    return true;
}
void checkBrowTint(){
    for(int tone=0;tone<=maximum(Field::hair_color);++tone){
        Profile p;
        p.values[unsigned(Field::hair_color)]=tone;
        const auto parts=mesh(p);
        auto find=[&](const char* group){
            auto part=std::ranges::find(parts,group,&Part::group);
            check(part!=parts.end());
            return part->material.baseColor;
        };
        check(find("brows")==find("hair0"));
    }
}
void metadata(const Parts& initial){
    static_assert(unsigned(Field::count)==24 && unsigned(Category::count)==4);
    constexpr int options[]{0,0,0,0,0,0,0,6,0,0,0,0,0,6,8,4,8,0,0,0,6,6,0,0};
    std::set<std::string> labels;
    for(unsigned i=0;i<unsigned(Field::count);++i){
        const auto f=static_cast<Field>(i);
        check(unsigned(category(f))==(i<5?0u:i<13?1u:i<17?2u:3u));
        check(*category_label(category(f)) && *label(f) && labels.insert(label(f)).second);
        check(minimum(f)==(options[i]?0:-10) && maximum(f)==(options[i]?options[i]-1:10));
        std::set<std::string> values;
        for(int n=minimum(f);n<=maximum(f);++n){
            const auto name=value_label(f,n);
            check(!name.empty() && values.insert(name).second);
        }
        Profile p;
        adjust(p,f,1);
        check(valid(p));
        if(equal(mesh(p),initial)){
            std::cerr<<"Inactive creator control "<<label(f)<<'\n';
            std::exit(1);
        }
        p.values[i]=maximum(f);
        adjust(p,f,1);
        check(p.values[i]==(options[i]?0:10));
        p.values[i]=minimum(f);
        adjust(p,f,-1);
        check(p.values[i]==(options[i]?maximum(f):-10));
        adjust(p,f,std::numeric_limits<int>::max());
        check(valid(p) && (options[i] || p.values[i]==10));
        adjust(p,f,std::numeric_limits<int>::min());
        check(valid(p) && (options[i] || p.values[i]==-10));
        p.values[i]=maximum(f)+1;
        check(!valid(p));
        p.values[i]=minimum(f)-1;
        check(!valid(p));
    }
}
}
int main(){
    const auto initial=mesh({});
    const auto triangles=validate(initial,{});
    verifyHands(initial);
    metadata(initial);
    checkBrowTint();
    check(equal(initial,mesh({})));
    for(unsigned i=0;i<64;++i){
        const auto p=randomize(i);
        check(p==randomize(i) && valid(p));
    }
    // Exercise every style, beard and both extremes of the anatomical targets.
    for(int hair=0;hair<=maximum(Field::hair);++hair){
        Profile p;
        for(unsigned j=0;j<p.values.size();++j){
            const auto f=static_cast<Field>(j);
            p.values[j]=hair%2?maximum(f):minimum(f);
        }
        p.values[unsigned(Field::hair)]=hair;
        p.values[unsigned(Field::facial_hair)]=hair%(maximum(Field::facial_hair)+1);
        const Pose step{1.5707963f,1.f,false};
        validate(mesh(p,step),step);
    }
    const auto profile=randomize(1987);
    const auto rest=mesh(profile);
    validate(rest,{});
    for(auto pose:{Pose{1.f,.7f,false},Pose{0,0,true}}){
        const auto posed=mesh(profile,pose);
        validate(posed,pose);
        check(!equal(rest,posed) && equal(posed,mesh(randomize(1987),pose)));
    }
    std::cout<<"Character has "<<triangles<<" triangles across "<<initial.size()
             <<" parts. Checked 24 fields, 6 hairstyles, 4 beard settings and both hands across 3 poses.\n";
}
