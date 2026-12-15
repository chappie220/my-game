#include "game/character/creator.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace omg::character;
namespace {
void check(bool ok){if(!ok){std::cerr<<"character creator invariant failed\n";std::exit(1);}}
void validate(const Mesh& m){
    check(m.vertices.size()>2000&&m.indices.size()>6000&&m.indices.size()%3==0);
    for(const auto& v:m.vertices){
        for(float x:v.position)check(std::isfinite(x));
        for(float c:v.color)check(c>=0&&c<=1);
        check(std::abs(std::hypot(v.normal[0],v.normal[1],v.normal[2])-1)<1e-5);
    }
    for(std::size_t i=0;i<m.indices.size();i+=3){
        for(int j=0;j<3;++j)check(m.indices[i+j]<m.vertices.size());
        auto a=m.vertices[m.indices[i]].position,b=m.vertices[m.indices[i+1]].position,c=m.vertices[m.indices[i+2]].position;
        for(int j=0;j<3;++j){b[j]-=a[j];c[j]-=a[j];}
        check(std::hypot(b[1]*c[2]-b[2]*c[1],b[2]*c[0]-b[0]*c[2],b[0]*c[1]-b[1]*c[0])>1e-11f);
    }
}
bool equal(const Mesh& a,const Mesh& b){
    if(a.indices!=b.indices||a.vertices.size()!=b.vertices.size())return false;
    for(std::size_t i=0;i<a.vertices.size();++i)
        if(a.vertices[i].position!=b.vertices[i].position||a.vertices[i].normal!=b.vertices[i].normal||a.vertices[i].color!=b.vertices[i].color)return false;
    return true;
}
}
int main(){
    auto initial=mesh({});
    validate(initial);
    for(unsigned i=0;i<static_cast<unsigned>(Field::count);++i){
        Profile p;adjust(p,static_cast<Field>(i),1);
        check(valid(p)&&!equal(mesh(p),initial));
    }
    Profile p;
    adjust(p,Field::height,std::numeric_limits<int>::max());check(p.values[5]==10);
    adjust(p,Field::height,std::numeric_limits<int>::min());check(p.values[5]==-10);
    adjust(p,Field::hair,-1);check(p.values[7]==3);
    for(unsigned i=0;i<64;++i){
        p=randomize(i);check(p==randomize(i)&&valid(p));
        Mesh rest=mesh(p),walking=mesh(p,{1.f,.7f,false}),seated=mesh(p,{0,0,true});
        validate(rest);validate(walking);validate(seated);
        check(equal(rest,mesh(randomize(i)))&&!equal(rest,walking)&&!equal(rest,seated));
    }
    std::cout<<"Character: all sliders observable, 64 profiles x 3 poses finite and non-degenerate, deterministic replay passed\n";
}
