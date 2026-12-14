#include "game/hillside/style.hpp"
#include "engine/hillside/housing_plan.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <stdexcept>
#include <tuple>

namespace {
using namespace omg::hillside;
using V = glm::dvec2;
constexpr auto terraceId = std::numeric_limits<std::uint32_t>::max();
void check(bool ok, const std::string &what) {
  if (!ok) throw std::runtime_error(what);
}
V xy(Point p) {return {p.x,p.y};}
V xaxis(const Box &b) {return {std::cos(b.yaw),std::sin(b.yaw)};}
V yaxis(const Box &b) {const auto x=xaxis(b);return {-x.y,x.x};}

// Independent corner projection, not the runtime's radius-based SAT.
// Include vertically separated desktop sockets and terrace canopy.
std::array<V,4> corners(const Box &b) {
  const auto c=xy(b.center),x=xaxis(b)*b.half.x;
  const auto y=yaxis(b)*(b.half.y*std::abs(std::cos(b.pitch))+
                         b.half.z*std::abs(std::sin(b.pitch)));
  return {c-x-y,c+x-y,c+x+y,c-x+y};
}
bool hit(const Box &a, const Box &b) {
  const auto z=[](const Box &x){return std::abs(std::sin(x.pitch))*x.half.y+
                                        std::abs(std::cos(x.pitch))*x.half.z;};
  if (std::abs(a.center.z-b.center.z)>=z(a)+z(b)-1e-6) return false;
  const auto ca=corners(a),cb=corners(b);
  for(auto n:{xaxis(a),yaxis(a),xaxis(b),yaxis(b)}) {
    auto range=[&](const auto &v){
      double lo=1e6,hi=-lo;
      for(auto p:v) {const double t=glm::dot(p,n);lo=std::min(lo,t);hi=std::max(hi,t);}
      return std::pair{lo,hi};
    };
    auto [a0,a1]=range(ca);
    auto [b0,b1]=range(cb);
    if(a1<=b0+1e-6||b1<=a0+1e-6) return false;
  }
  return true;
}

using Key=std::tuple<StylePack,std::string,double,double,double>;
struct Audit {
  std::set<Key> tested;
  std::size_t pairs{},shellTests{},flexes{},instances{},homes{};
  void verify(StylePack pack,const SceneData &s) {
    auto roof=facadeMesh(pack,s);
    check(!roof.indices.empty()&&((roof.bounds.maximum.z>7.f)==(pack==StylePack::RuralCabin)),
          "roof profile");
    std::map<std::uint32_t,std::set<std::string>> byRoom;
    for(std::size_t i=0;i<s.props.size();++i) {
      const auto &p=s.props[i];
      const auto &b=p.box;
      byRoom[p.room].insert(p.asset);
      if(tested.emplace(pack,p.asset,b.half.x,b.half.y,b.half.z).second){
        auto mesh=propMesh(pack,p);
        auto h=glm::vec3{b.half.x,b.half.y,b.half.z};
        check(!mesh.indices.empty(),"empty "+p.asset);
        for (auto &v:mesh.vertices)
          check(glm::all(glm::lessThanEqual(glm::abs(v.position),h+1e-5f)),
                "outside mesh envelope "+p.asset);
        check(std::abs(mesh.bounds.minimum.z+h.z)<1.e-5,"unsupported "+p.asset);
      }
      const bool balcony=p.room==terraceId;
      const auto center=balcony?s.terrace:s.rooms.at(p.room).center;
      const auto half=balcony?s.terraceHalf:s.rooms.at(p.room).half;
      for(auto corner:corners(b))
        check(glm::all(glm::lessThanEqual(glm::abs(corner-xy(center)),xy(half)+1e-6)),
              "room bound "+p.asset);
      if (p.asset=="rug" || p.asset=="yoga_mat") {
        check(!b.solid,"blocking textile");
        continue;
      }
      for(std::size_t j=0;j<i;++j) {
        auto &o=s.props[j];
        if(o.asset=="rug"||o.asset=="yoga_mat")continue;
        ++pairs;
        if(hit(b,o.box))throw std::runtime_error("overlap "+p.asset+" "+o.asset);
      }
      for(auto &o:s.shell) {
        ++shellTests;
        if(hit(b,o))throw std::runtime_error("shell overlap "+p.asset+" "+o.material);
      }
    }
    for(const auto &r:s.rooms) {
      auto &g=byRoom[r.id];
      if(!r.role){check(g.empty(),"blocked stair");continue;}
      check(g.contains("pendant"),"missing ceiling light");
      if(r.role!=omg::home::FLEX)continue;
      ++flexes;
      auto has=[&](std::initializer_list<std::string> names){
        for(auto &name:names)check(g.contains(name),"flexroom missing "+name);
      };
      switch(preset(s.seed,r.id)) {
        case FlexRoomPreset::Study:has({"desk","bookcase","rug"});break;
        case FlexRoomPreset::HomeGym:has({"yoga_mat","dumbbell_rack","mirror"});break;
        case FlexRoomPreset::Storage:has({"storage_rack","storage_boxes"});break;
        case FlexRoomPreset::Lounge:has({"rug","low_table","accent_chair","floor_lamp"});break;
      }
    }
    auto &patio=byRoom[terraceId];
    for(auto tag:{"patio_table","patio_chair","parasol","canopy","planter"})
      check(patio.contains(tag),std::string("terrace missing ")+tag);
    check(std::ranges::count(s.props,"patio_chair",&Prop::asset)==2,"missing bistro pair");
    check(patio.contains("lounger")==(pack==StylePack::CoastalVilla),"coastal selection");
    instances+=s.props.size();++homes;
  }
};
} // namespace
int main(int argc,char **argv) try {
  if(argc<2||argc>3)throw std::invalid_argument("weights [seed-count]");
  const auto count=argc==3?std::stoul(argv[2]):1ul;
  check(count && count<=10000,"bad count");
  bool rejected=false;
  try{(void)parseStyle("typo");}catch(const std::invalid_argument&){rejected=true;}
  check(rejected,"unknown pack");
  Box test{{},{1.,.2,.5},std::numbers::pi/4.,"test"};
  auto cross=test;
  cross.yaw=-test.yaw;
  cross.center={.69,.69,0};
  check(hit(test,cross),"diagonal negative control");
  Audit audit;
  for(unsigned k=0;k<count;++k) {
    const auto seed=argc==3?k:4;
    auto base=generateLayout(seed,argv[1]);
    for(auto name:{"urban_modern","rural_cabin","coastal_villa"}) {
      auto pack=parseStyle(name);
      auto data=base;
      try {
        dress(data,pack);
        audit.verify(pack,data);
      } catch(const std::exception &e) {
        std::cerr<<"seed="<<seed<<" pack="<<name<<" ";
        throw;
      }
    }
    std::cout<<"seed="<<seed<<" styles=3 verified\n"<<std::flush;
  }
  std::cout<<"homes="<<audit.homes<<" flex="<<audit.flexes<<" props="<<audit.instances
           <<" mesh_variants="<<audit.tested.size()<<" nontextile_pairs="<<audit.pairs
           <<" prop_shell_pairs="<<audit.shellTests<<" overlaps=0\n";
  return 0;
} catch(const std::exception &e) {
  std::cerr<<e.what()<<"\n";
  return 1;
}
