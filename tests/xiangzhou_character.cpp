#include "game/character/creator.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <set>
#include <source_location>
#include <utility>

using namespace omg::character;
namespace {
void check(bool ok,std::source_location where=std::source_location::current()){
    if(!ok){
        std::cerr<<"Character invariant failed on line "<<where.line()<<'\n';
        std::exit(1);
    }
}
void validate(const Mesh& m,Pose pose){
    check(m.indices.size()%3==0 && m.indices.size()/3>=28000 && m.indices.size()/3<=45000);
    std::array<unsigned,5> groups{};
    std::array<unsigned,2> hands{},eyes{};
    float low=2,high=0,left=0,right=0;
    for(const auto& v:m.vertices){
        for(float x:v.position) check(std::isfinite(x));
        for(float c:v.color) check(c>=0 && c<=1);
        for(float u:v.uv) check(std::isfinite(u));
        check(std::abs(v.surface_param)<=1.f);
        const auto [tx,ty,tz]=v.tangent;
        check(std::abs(std::hypot(tx,ty,tz)-1)<1e-5);
        check(std::abs(tx*v.normal[0]+ty*v.normal[1]+tz*v.normal[2])<1e-5);
        check(std::abs(std::hypot(v.normal[0],v.normal[1],v.normal[2])-1)<1e-5);
        const auto [x,y,z]=v.position;
        low=std::min(low,z);
        high=std::max(high,z);
        left=std::min(left,x);
        right=std::max(right,x);
    }
    check(high>(pose.gait_weight>0?1.52f:1.56f) && high<1.91f && right-left>.39f && right-left<.69f);
    if(!pose.seated) check(std::abs(low)<.001f);
    else check(low>.5f && high-low+.235f<1.46f);
    unsigned face=0;
    for(const auto& v:m.vertices){
        const auto [x,y,z]=v.position;
        if(v.material==MaterialGroup::eyes){
            check(std::abs(x)>.010f && std::abs(x)<.056f && y>.04f && y<.12f);
            check(high-z>.10f && high-z<.19f);
            ++eyes[x>0];
        }
        if(v.material==MaterialGroup::skin){
            if(high-z<.25f && y>.025f) ++face;
            if(std::abs(x)>.14f && z<(pose.seated?1.14f:.85f) && (!pose.seated || y>.23f))
                ++hands[x>0];
        }
    }
    check(face>900 && eyes[0]>100 && eyes[1]>100 && hands[0]>90 && hands[1]>90);
    for(std::size_t i=0;i<m.indices.size();i+=3){
        for(int j=0;j<3;++j) check(m.indices[i+j]<m.vertices.size());
        const auto group=m.vertices[m.indices[i]].material;
        check(unsigned(group)<groups.size());
        ++groups[unsigned(group)];
        for(int j=1;j<3;++j) check(m.vertices[m.indices[i+j]].material==group);
        auto a=m.vertices[m.indices[i]].position,b=m.vertices[m.indices[i+1]].position,c=m.vertices[m.indices[i+2]].position;
        for(int j=0;j<3;++j){b[j]-=a[j];c[j]-=a[j];}
        check(std::hypot(b[1]*c[2]-b[2]*c[1],b[2]*c[0]-b[0]*c[2],b[0]*c[1]-b[1]*c[0])>1e-11f);
    }
    for(auto n:groups) check(n>0);
}
bool equal(const Mesh& a,const Mesh& b){
    if(a.indices!=b.indices || a.vertices.size()!=b.vertices.size()) return false;
    for(std::size_t i=0;i<a.vertices.size();++i){
        const auto& x=a.vertices[i];
        const auto& y=b.vertices[i];
        if(x.position!=y.position || x.normal!=y.normal || x.color!=y.color || x.material!=y.material ||
           x.uv!=y.uv || x.surface_param!=y.surface_param || x.tangent!=y.tangent)
            return false;
    }
    return true;
}
void metadata(const Mesh& initial){
    static_assert(unsigned(Field::count)==22 && unsigned(Category::count)==4);
    constexpr int options[]{0,0,0,0,0,0,0,6,0,0,0,0,0,6,8,4,8,0,0,0,6,6};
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
        check(valid(p) && !equal(mesh(p),initial));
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
    validate(initial,{});
    metadata(initial);
    Profile stubble;
    adjust(stubble,Field::facial_hair,1);
    bool lip=false,follicles=false,limbus=false,shadow=false;
    for(const auto& v:mesh(stubble).vertices){
        if(v.material==MaterialGroup::skin){
            lip|=v.surface_param>.95f;
            follicles|=v.surface_param<-.95f;
        }
        if(v.material==MaterialGroup::eyes){
            limbus|=std::abs(std::hypot(v.uv[0],v.uv[1])-1.f)<.15f;
            shadow|=v.uv[1]>.5f && v.surface_param<.75f;
        }
    }
    check(lip && follicles && limbus && shadow);
    float eyeHeight=0;
    unsigned eyeCount=0;
    for(const auto& v:initial.vertices) if(v.material==MaterialGroup::eyes){
        eyeHeight+=v.position[2];
        ++eyeCount;
    }
    check(std::abs(eyeHeight/eyeCount-1.58f)<.002f);
    for(int hair=0;hair<=maximum(Field::hair);++hair){
        for(int beard=0;beard<=maximum(Field::facial_hair);++beard){
            Profile p;
            for(unsigned j=0;j<p.values.size();++j){
                const auto f=static_cast<Field>(j);
                p.values[j]=(hair+beard)%2?maximum(f):minimum(f);
            }
            p.values[unsigned(Field::hair)]=hair;
            p.values[unsigned(Field::facial_hair)]=beard;
            const Pose step{1.5707963f,1.f,false};
            validate(mesh(p,step),step);
        }
    }
    for(unsigned i=0;i<64;++i){
        const auto p=randomize(i);
        check(p==randomize(i) && valid(p));
        Mesh rest;
        for(auto pose:{Pose{},Pose{1.f,.7f,false},Pose{0,0,true}}){
            auto result=mesh(p,pose);
            validate(result,pose);
            check(equal(result,mesh(randomize(i),pose)));
            if(rest.vertices.empty()) rest=std::move(result);
            else check(!equal(result,rest));
        }
    }
    std::cout<<"Character: "<<initial.vertices.size()<<" vertices, "<<initial.indices.size()/3
             <<" triangles. 22 fields, 5 materials, 64 profiles x 3 poses replayed.\n";
}
