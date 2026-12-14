#include "game/hillside/style_material.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg::hillside {
namespace design {
namespace {
constexpr Paint diffuser{{1.,.82,.47},Finish::Luminous,.53};
constexpr Paint glassBlue{{.237,.421,.511},Finish::Brushed,.18};

// Asset-local +Y is the front, Z is height from the finished support.
// Use colour and construction variants instead of changing occupancy or
// guessing extents from a two-corner, axis-aligned world-space projection.
struct Studio {
  Maker m;
  const Palette &p;
  StylePack pack;
  double w, d, h;

  void seating(bool sofa, bool chair) const {
    auto cloth = sofa ? p.textile : p.accent;
    const double arm = sofa ? .14 : .085;
    legs(m,w-.105,d-.126,.17,p.wood);
    m.soft({0,0,.165},{w-.034,d-.03,.101},.032,p.wood);
    m.soft({0,0,.226},{w,d,.103},.044,cloth);
    m.soft({0,-d*.5+.064,h*.61},{w-.012,.125,.67*h},.052,p.wood);
    if (chair || pack==StylePack::CoastalVilla) {
      // Exposed oak arms with woven cane panels on the coastal variant.
      for (double side : {-1.,1.}) {
        const double x=side*(w*.5-arm*.5);
        for (double t : {-1.,1.})
          m.rod({x,t*d*.37,.212},{x,t*d*.4,.61},.021,p.wood);
        m.soft({x,0,.60},{arm,d*.87,.051},.02,p.wood);
        if(pack==StylePack::CoastalVilla) {
          for (double y=-.37*d;y<.37*d;y+=.024)
            m.rod({x,y,.274},{x,y,.576},.006,maple);
          for(double z=.29;z<.57;z+=.024)
            m.rod({x-.008,-d*.39,z},{x-.008,d*.39,z},.006,p.wood);
        }
      }
    } else {
      for (double side : {-1.,1.}) {
        double x=side*(w-arm)*.5;
        m.soft({x,.016,.428},{arm,d-.052,.36},.061,cloth);
        m.soft({x,.016,.601},{arm*.97,d-.06,.052},.023,cloth);
      }
    }
    const int parts=sofa?3:1;
    const double span=(w-2*arm-.01)/parts;
    for(int i=0;i<parts;++i) {
      const double x=(i+.5-parts*.5)*span;
      m.soft({x,.061,.365},{span-.007,d-.17,.174},.061,cloth);
      m.tilted({x,-d*.5+.206,.405+(h-.405)*.5},.14)
          .soft({},{span-.01,.179,h-.411},.068,cloth);
    }
    if (sofa) {
      for(double s : {-1.,1.}) {
        auto pillow = m.at({s*(w*.5-.375),-.016,.609},
                           glm::normalize(Vec{1.,s*.156,0}));
        pillow.tilted({},.26).soft({},{.368,.147,.336},.083,
                                    s<0 ? p.accent : cream);
      }
    }
  }
  void table(bool dining, bool writing) const {
    legs(m,w-.119,d-.116,h-.052,pack==StylePack::UrbanModern?iron:p.wood);
    const double t=dining?.062:.046;
    m.soft({0,0,h-t/2},{w,d,t},writing?.024:.063,
           dining&&pack==StylePack::CoastalVilla?porcelain:p.wood);
    if (writing) {
      m.soft({0,0,h-.103},{w-.187,d-.165,.111},.018,p.wood);
      for(double side : {-1.,1.}) {
        m.box({w*.19*side,d*.5-.074,h-.104},{w*.375,.025,.094},oak);
        m.rod({w*.19*side,d*.5-.06,h-.104},{w*.19*side,d*.5-.03,h-.104},.015,brass);
      }
    } else if (!dining) {
      m.soft({0,0,.146},{w-.13,d-.116,.024},.052,maple);
      auto b=m.at({-.15*w,0,.158},glm::normalize(Vec{.97,.128,0}));
      journal(b,p.accent);
    }
  }
  void cabinet(bool fridge, bool tall) const {
    const auto face=fridge?steel:p.wood, side=fridge?iron:p.frame;
    const double top=fridge?h-.015:h-.035;
    m.box({0,-.022,.04},{w-.063,d-.08,.08},side);
    m.soft({0,-.032,(top+.078)*.5},{w-.012,d-.064,top-.078},.021,side);
    m.soft({0,0,(top+h)*.5},{w,d,h-top},.019,face);
    for (double sign : {-1.,1.}) {
      if (tall) {
        const double x=sign*w*.246;
        m.soft({x,d*.5-.05,(top+.078)*.5},{w*.486,.046,top-.09},.013,face);
        m.rod({sign*.04,d*.5-.019,.92},{sign*.04,d*.5-.019,1.17},.008,brass);
      } else {
        const double seam=fridge?.58:(top+.08)*.5;
        const double base=sign<0?.083:seam+.006;
        const double up=sign<0?seam-.006:top-.003;
        m.soft({0,d*.5-.045,(base+up)/2},{w-.015,.046,up-base},.018,face);
        m.box({0,d*.5-.017,seam+sign*.047},{w*.44,.031,.017},fridge?iron:brass);
      }
    }
    if (fridge) {
      m.soft({0,d*.5-.018,1.48},{.172,.022,.243},.018,ink);
      for(int i=0;i<3;++i)
        m.box({0,d*.5-.006,1.51-.027*i},{.086-.017*i,.004,.007},diffuser);
    }
  }

  void bed() const {
    legs(m,w-.163,d-.163,.164,p.wood);
    m.soft({0,0,.19},{w,d,.187},.037,p.wood);
    m.soft({0,-d*.5+.052,h*.55},{w,.10,h*.9},.04,p.wood);
    const int folds=w>1.4?7:5;
    for(int i=0;i<folds;++i)
      m.soft({(i+.5-folds*.5)*w/folds,-d*.5+.132,h*.68},
             {w/folds-.008,.082,h*.50},.035,p.textile);
    m.soft({0,.047,.367},{w-.055,d-.112,.216},.078,cream);
    m.soft({0,.24,.492},{w-.023,d-.51,.141},.09,p.textile);
    m.soft({0,.68,.577},{w-.011,.571,.039},.027,p.accent);
    for(double y:{.435,.922})
      m.panel({0,y,.597},{w-.141,0,0},Y*.014,cream);
    int count=w>1.4?2:1;
    for(int i=0;i<count;++i)
      m.tilted({(i+.5-count*.5)*w*.45,-.621,.575},-.081)
          .soft({},{std::min(.695,.85*w/count),.385,.161},.119,cream);
  }

  void shelf(bool storage) const {
    for(double x : {-1.,1.}) {
      m.box({x*(w*.5-.016),0,h*.5},{.032,d,h},p.wood);
      if(storage)
        m.box({x*(w*.5-.035),0,h*.5},{.009,d-.034,h-.023},iron);
    }
    if (!storage) m.box({0,-d*.5+.009,h*.5},{w-.064,.018,h},oak);
    const int rows = storage ? 4 : 5;
    const double pitch=(h-.105)/rows;
    for(int j=0;j<=rows;++j){
      const auto z=.085+j*pitch;
      m.box({0,0,z},{w-.063,d,.034},storage?iron:p.wood);
      if(j==rows)break;
      const double deck=z+.017;
      if (storage) {
        for (int i=0;i<3;++i) {
          double span=(w-.115)/3., x=(i-1)*span;
          auto finish= ((i+j)%2) ? canvas:teal;
          m.soft({x,0,deck+.125},{span-.014,d-.038,.25},.019,finish);
          m.soft({x,0,deck+.253},{span-.004,d-.023,.026},.012,cream);
          for (double side : {-1.,1.})
            m.box({x,side*(d*.5-.015),deck+.14},{.129,.009,.052},pulp);
        }
      } else {
        int n=std::max(3, int((w-.117)/.054)-(j%3));
        auto b=m.at({w*.5-.056,.034,deck},-X);
        books(b,n,27*j+18);
        if(w>.68) {
          auto art=m.at({-w*.5+.146,0,deck});
          if(j%2) plant(art,.29,53);
          else art.turn({},{{.054,0},{.069,.031},{.061,.088},{.028,.159},{.031,.181}},clay);
        }
      }
    }
  }

  void wash(bool kitchen) const {
    const double top = h - (kitchen?.025:.133);
    const int count=kitchen?4:2;
    const double bs=kitchen?-.54*w*.5:0;
    m.box({0,-.013,.06},{w-.066,d-.082,.12},iron);
    m.box({0,-.03,top*.49},{w-.031,d-.064,top*.87},p.wood);
    for (int j=0;j<count;++j) {
      double x=w/count*(j+.5-count*.5);
      const bool oven=kitchen&&j==count-1;
      m.box({x,d*.5-.038,top*.53},{w/count-.014,.03,top*.8},oven?iron:p.wood);
      m.box({x,d*.5-.017,top*.835},{w/count*.53,.029,.016},oven?steel:brass);
      if(oven){
        m.soft({x,d*.5-.02,top*.441},{w/count*.83,.009,.371},.011,ink);
        for(double s:{-1.,1.})
          m.at({x+s*.162,d*.5-.021,top*.72},X,Y)
              .turn({},{{.025,0},{.026,.018}},steel);
      }
    }
    if(!kitchen) {
      m.soft({0,0,top-.029},{w,d,.058},.016,porcelain);
      basin(m.at({0,0,top}));
      return;
    }
    auto stone=[&](double a,double b,double y,double depth){
      m.box({(a+b)*.5,y,top-.032},{b-a,depth,.064},porcelain);
    };
    stone(-w*.5,bs-.229,0,d);stone(bs+.229,w*.5,0,d);
    stone(bs-.229,bs+.229,.235,.13);stone(bs-.229,bs+.229,-.235,.13);
    m.box({bs,0,top-.083},{.458,.34,.031},steel);
    for(double s:{-1.,1.}){
      m.box({bs+.224*s,0,top-.037},{.01,.34,.074},steel);
      m.box({bs,.165*s,top-.037},{.44,.01,.074},steel);
    }
    m.soft({w*.37,0,top+.007},{.586,.484,.014},.029,ink);
    for(double x:{-.143,.143})for(double y:{-.116,.116})
      m.turn({w*.37+x,y,top+.014},{{.095,0},{.094,.006},{.082,.006},{.081,.002}},iron,18);
    m.soft({0,0,top+.0125},{.307,.243,.025},.043,maple);
  }

  void outdoor(std::string_view id) const {
    if(id=="patio_table") {
      m.turn({},{{.265,0},{.28,.017},{.084,.055},{.047,.074},
                 {.041,.662},{.235,.701},{.229,.716}},p.frame,20);
      m.turn({0,0,.711},{{w*.48,0},{w*.5,.013},{w*.5,.035},{w*.49,.044}},p.wood,24);
    } else if(id=="lounger") {
      legs(m,w-.087,d-.117,.247,p.wood);
      m.soft({0,0,.248},{w,d,.068},.042,p.wood);
      m.soft({0,.313,.336},{w-.019,d-.646,.108},.048,cream);
      auto back=m.tilted({0,-.555,.554},-.756);
      back.soft({},{w-.014,.82,.112},.032,p.accent);
      back.soft({0,-.23,.088},{w-.08,.196,.081},.039,cream);
    } else if(id=="parasol") {
      m.turn({},{{.141,0},{.144,.077},{.047,.114},{.032,.124},{.027,h}},p.frame,16);
    } else {
      // Top and underside share the same asymmetric side post socket.
      m.rod({0,-.55,0},{0,-.55,.161},.019,p.frame);
      m.rod({0,-.55,.161},{0,0,.308},.017,p.frame);
      constexpr int n=12;
      const Vec center{0,0,.356};
      auto ring=[](int i, double r, double z) {
        const double a=double(i)*tau/n;
        return Vec{std::cos(a)*r,std::sin(a)*r,z};
      };
      for(int i=0;i<n;++i) {
        auto a=ring(i,.81,.098), b=ring(i+1,.81,.098);
        auto c=ring(i,.18,.34), e=ring(i+1,.18,.34);
        const auto stripe=i%2?cream:p.outdoor;
        m.quad(a,b,e,c,stripe);
        // Separate the lining from the upper cloth to prevent depth ties.
        // The valance and the central ferrule already close both edges.
        const auto lining = .004*Z;
        m.quad(c-lining,e-lining,b-lining,a-lining,stripe);
        m.quad(a-Z*.087,b-Z*.087,b,a,stripe);
        m.rod(a-Z*.012,center-Z*.041,.008,p.wood);
      }
      m.turn({},{{.184,.326},{.183,.341},{.018,.378}},p.frame,12);
    }
  }

  void fitness(std::string_view id) const {
    if (id=="yoga_mat") {
      m.soft({0,0,h*.5},{w,d,h},.034,p.accent);
      for(double side:{-1.,1.})
        m.panel({side*(w*.5-.079),0,h+.0003},.014*X,(d-.086)*Y,cream);
    } else if(id=="mirror") {
      m.soft({0,0,h*.5},{w,d,h},.022,p.wood);
      m.panel({0,d*.5+.0004,h*.5},-X*(w-.055),Z*(h-.063),glassBlue);
    } else {
      for (double side:{-1.,1.}) {
        m.rod({side*(w*.5-.024),-.08,.02},{side*(w*.5-.024),.03,.59},.018,iron);
        m.box({side*(w*.5-.024),0,.019},{.043,d,.038},iron);
      }
      int count=w>.8?5:3;
      for (double z:{.152,.34,.529}) {
        m.box({0,0,z},{w-.064,.279,.029},iron);
        for(int i=0;i<count;++i){
          const auto x=(i+.5-count*.5)*(w-.086)/count;
          m.rod({x,-.124,z+.076},{x,.124,z+.076},.014,steel);
          for(double s:{-1.,1.})
            m.at({x,.081*s,z+.076},X,s*Y)
                .turn({},{{.059,0},{.062,.009},{.062,.046},{.052,.058}},ink,8);
        }
      }
    }
  }

  void accessory(std::string_view id) const {
    if(id=="table_lamp" || id=="floor_lamp") {
      m.turn({},{{w*.4,0},{w*.42,.019},{.023,.035},{.014,h-.086}},brass,16);
      m.turn(Z*(h-w*.69),{{.50*w,0},{.36*w,.69*w}},cream,24);
      m.turn(Z*(h-w*.69),{{.47*w,-.001},{.47*w,.006}},diffuser,20);
    } else if(id=="pendant") {
      m.turn({},{{.12,0},{.18,.011},{.19,.035},{.121,.101},{.03,.113}},diffuser,20);
      m.turn({},{{.109,.098},{.039,.128},{.006,.139},{.006,h-.029},
                 {.061,h-.028},{.061,h}},p.frame,20);
    } else if(id=="journal") journal(m,p.accent);
    else if(id=="books") books(m.at({.135,0,0},-X),5,12);
    else if(id=="cup") tea(m);
    else if(id=="artwork") print(m.at({0,0,h*.5},-X),pack==StylePack::CoastalVilla?3:1);
    else if(id=="tap") tap(m.at({0,-.091,0},-X),steel);
    else if(id=="setting") {
      m.turn({-.031,0,0},{{.077,0},{.113,.019},{.099,.02},{.069,.009}},china,20);
      m.turn({.111,.086,0},{{.034,0},{.042,.074},{.037,.074},{.036,.063}},p.frame);
      m.rod({.103,-.127,.009},{.103,.011,.009},.006,steel);
    } else if(id=="fruit") {
      m.turn({},{{.058,0},{.125,.089},{.113,.089},{.057,.023}},p.frame,20);
      for (int i=0;i<5;++i){
        const auto angle=i*tau/5.;
        m.turn({.062*std::cos(angle),.062*std::sin(angle),.063},
               {{.026,0},{.047,.038},{.039,.072},{.011,.082}},i%2?clay:maple);
      }
    } else if(id=="storage_boxes") {
      for(double z:{0.,.255}) {
        m.soft({0,0,z+.114},{w-.021,d-.021,.228},.019,canvas);
        m.soft({0,0,z+.241},{w,d,.026},.012,p.accent);
        m.box({0,d*.5-.006,z+.127},{.154,.008,.059},pulp);
      }
    } else if(id=="toilet") {
      m.turn({0,.103,0},{{.101,0},{.119,.142},{.185,.298},{.18,.382},
                         {.174,.408},{.122,.408},{.089,.307}},china,20,true,1.);
      m.soft({0,-.205,.531},{w-.021,.23,.489},.04,china);
      m.turn({0,-.205,.77},{{.031,0},{.028,.01}},steel);
    } else if(id=="shower") {
      m.soft({0,0,.044},{w,d,.088},.041,china);
      for(double side : {-1.,1.})
        m.box({(w*.5-.042)*side,-d*.5+.045,h*.5},{.03,.036,h},steel);
      m.panel({0,-d*.5+.019,h*.5},-X*(w-.02),Z*h,porcelain);
      m.rod({0,-.342,.68},{0,-.342,1.99},.017,steel);
      m.rod({0,-.342,1.99},{0,-.063,1.99},.017,steel);
      m.turn({0,-.062,1.923},{{.134,0},{.14,.019},{.031,.059}},steel,18);
      m.rod({-.127,-.345,.863},{.127,-.345,.863},.043,steel);
    } else
      throw std::invalid_argument("unregistered hillside asset " + std::string(id));
  }

  void foliage() const {
    // Upright broad leaves are grown directly inside the selected pot class.
    // A tall narrow indoor pot is not a uniformly scaled outdoor shrub.
    double r=std::min(w,d)*.5;
    m.turn({},{{r*.53,0},{r*.71,h*.23},{r*.75,h*.24},
              {r*.75,h*.26},{r*.65,h*.26},{r*.62,h*.234}},clay,18);
    m.turn(Z*(h*.234),{{r*.62,0},{r*.63,.006}},walnut,18);
    for (int i=0;i<21;++i) {
      double phase=i*2.399;
      Vec outward{std::cos(phase),std::sin(phase),0};
      Vec span=glm::cross(outward,Z)*r*.26;
      const double growth=i/20.;
      Vec stem=outward*(r*(.48-.38*growth))+Z*(h*(.42+.22*growth));
      Vec tip=outward*(r*(.98-.84*growth))+Z*(h*(.43+.57*growth));
      Vec lift=glm::mix(stem,tip,.43)+Z*(h*.074);
      m.rod(outward*r*.09+Z*h*.23,stem,.004,p.wood);
      Paint leaf{{.031f,float(.129+.143*growth),.043f},Finish::Leaf,.61};
      for(double side:{-1.,1.}) {
        Vec mid=glm::mix(stem,tip,.44)+span*side+Z*(h*.034);
        auto row=m.start();
        Vec t=glm::normalize(tip-stem);
        Vec n=glm::normalize(glm::cross(mid-stem,t))*side;
        for(auto v:{stem,mid,tip,lift})
          m.vertex(v,n,t,{glm::dot(v,t),glm::dot(v,glm::cross(n,t))},leaf);
        m.triangle(row,row+1,row+3);
        m.triangle(row+1,row+2,row+3);
        m.triangle(row+3,row+1,row);
        m.triangle(row+3,row+2,row+1);
      }
    }
  }

  void build(std::string_view id) const {
    if(id=="sofa" || id=="accent_chair") seating(id=="sofa",id=="accent_chair");
    else if(id=="dining_chair" || id=="patio_chair") {
      chair(m,id=="dining_chair"?p.textile:p.outdoor);
      if (pack==StylePack::CoastalVilla) {
        for(double x=-.17;x<.18;x+=.022)
          m.rod({x,-.198,.485},{x,-.211,.688},.005,maple);
      }
    } else if(id=="desk" || id=="coffee_table" || id=="low_table" || id=="dining_table")
      table(id=="dining_table",id=="desk");
    else if(id=="tv_console") {
      Studio base{m,p,pack,w,d,.386};
      base.cabinet(false,false);
      for(double a:{-.381,.381})
        m.rod({a,.087,.386},{a,-.011,.573},.018,iron);
      m.soft({0,-.013,.938},{w*.938,.067,.961},.022,iron);
      m.panel({0,.021,.938},-X*(w*.938-.042),Z*.921,ink);
      m.panel({0,.022,.467},-X*.039,Z*.005,diffuser);
    } else if(id=="nightstand"||id=="wardrobe"||id=="fridge")
      cabinet(id=="fridge",id=="wardrobe");
    else if(id=="rug") {
      if (w>1.13) rug(m,w,d,p.accent);
      else {
        m.box({0,0,.005},{w,d,.01},{p.accent.color,Finish::Rug,.87});
        for(double side:{-1.,1.})
          m.panel({0,side*(d*.5-.08),.0104},X*(w-.09),Y*.026,cream);
      }
    }
    else if(id=="single_bed"||id=="double_bed") bed();
    else if(id=="storage_rack"||id=="bookcase") shelf(id=="storage_rack");
    else if(id=="kitchen_counter"||id=="vanity_sink") wash(id=="kitchen_counter");
    else if(id=="plant"||id=="planter") foliage();
    else if(id=="patio_table"||id=="parasol"||id=="canopy"||id=="lounger") outdoor(id);
    else if(id=="mirror"||id=="yoga_mat"||id=="dumbbell_rack") fitness(id);
    else accessory(id);
  }
};
} // namespace
} // namespace design

Mesh propMesh(StylePack pack, const Prop &prop) {
  const auto &p = design::palette(pack);
  city::home::Fitout fit;
  const auto half = prop.box.half;
  design::Studio{design::Maker{fit},p,pack,2*half.x,2*half.y,2*half.z}.build(prop.asset);
  auto &mesh=fit.mesh;
  mesh.finalize();
  // Bake a support-centred prototype once. Geometry is kept inside its
  // reserved envelope even for leaning cushions and overhanging foliage.
  const auto mid=(mesh.bounds.minimum+mesh.bounds.maximum)*.5f;
  const glm::vec3 span=mesh.bounds.maximum-mesh.bounds.minimum;
  const glm::vec3 size{2*half.x,2*half.y,2*half.z};
  if(glm::any(glm::lessThanEqual(span,glm::vec3(0))))
    throw std::invalid_argument("invalid hillside asset extent");
  const auto scale=glm::min(size/span, glm::vec3(1.08f));
  if (glm::any(glm::lessThan(scale,glm::vec3(.90f))))
    throw std::logic_error("no compatible furniture scale for " + prop.asset);
  const auto foot = (span.z * scale.z - size.z) * .5f;
  for(auto &v:mesh.vertices) {
    v.position=(v.position-mid)*scale;
    v.position.z += foot;
    v.normal=glm::normalize(v.normal/scale);
    const auto t=glm::normalize(glm::vec3(v.tangent)*scale);
    v.tangent=glm::vec4{t,v.tangent.w};
  }
  mesh.finalize();
  return std::move(mesh);
}
} // namespace omg::hillside
