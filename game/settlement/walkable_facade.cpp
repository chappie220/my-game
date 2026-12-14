#include "game/settlement/walkable_facade.hpp"
#include <initializer_list>

namespace omg::settlement::walkable {
namespace {
using F=Finish;
struct Facade {
    std::vector<FacadePart> parts;
    void add(F f,double x0,double x1,double y0,double y1,double z0,double z1) {
        if(x0<x1 && y0<y1 && z0<z1)
            parts.push_back({{(x0+x1)*.5,(y0+y1)*.5,(z0+z1)*.5},
                             {(x1-x0)*.5,(y1-y0)*.5,(z1-z0)*.5},f});
    }
    void panel(F f,double x0,double x1,double y,double z0,double z1,double t=.16) {
        add(f,x0,x1,y,y+t,z0,z1);
    }
    void backAndSides(F f,double x,double y,double z,double h) {
        panel(f,-x,x,y-.16,z,h);
        add(f,-x,-x+.16,-y+.16,y-.16,z,h);
        add(f,x-.16,x,-y+.16,y-.16,z,h);
    }
    void shop(double lo,double hi,double entry,double y,F sign) {
        panel(F::Masonry,lo,hi,y,2.72,3.52);
        panel(F::Trim,lo,hi,y-.63,2.68,2.79,.70);
        panel(sign,lo+.2,hi-.2,y-.635,2.81,3.27,.06);
        panel(F::Window,lo+.1,entry-.75,y+.03,.16,2.62,.028);
        panel(F::Window,entry+.75,hi-.1,y+.03,.16,2.62,.028);
        panel(F::Door,entry-.71,entry+.71,y+.02,.03,2.56,.055);
        panel(F::Masonry,lo,hi,y,.0,.16);
        panel(F::Trim,lo,hi,y,2.62,2.70,.1);
        for(double x:{lo+.04,(lo+entry-.75)*.5,entry-.75,entry,entry+.75,(entry+.75+hi)*.5,hi-.04})
            panel(F::Trim,x-.025,x+.025,y,0,2.64,.09);
    }
    void slit(double x,double w,double y,double z,double h,F wall,double sill){
        panel(wall,x-w*.5,x+w*.5,y,z,z+sill);
        panel(wall,x-w*.5,x+w*.5,y,z+h-.30,z+h);
        panel(F::Window,x-w*.5,x+w*.5,y+.06,z+sill,z+h-.30,.022);
        panel(F::Trim,x-.023,x+.023,y,z+sill,z+h-.30,.105);
    }
};
}
std::vector<FacadePart> exterior(const Parcel &p) {
    Facade b;
    if(p.kind==Kind::Cafe||p.kind==Kind::Store){
        b.backAndSides(F::Masonry,4.8,3.9,0,3.52);
        b.shop(-4.8,4.8,-.60,-3.9,p.kind==Kind::Cafe?F::CafeSign:F::StoreSign);
        b.add(F::Roof,-4.8,4.8,-3.9,3.9,3.52,3.60);
    } else if(p.kind==Kind::HillsideHouse) {
        const auto s=p.seed;
        const double w=(11.+.05*double(s%10))*.5,d=(9.25+.05*double((s*17)%6))*.5;
        const double e=(s%2?1.:-1.)*(s%7==0?3.45:.9+.08*double((s*7)%10));
        const double u=7.15+.025*double((s*23)%5);
        const auto wall=p.style=="rural_cabin"?F::Wood:F::Masonry;
        b.add(F::Stone,-w,w,-d,d,-.42,0);
        b.backAndSides(wall,w,d,0,2.85);
        b.panel(wall,-w,e-.68,-d,0,2.85);
        b.panel(wall,e+.68,w,-d,0,2.85);
        b.panel(wall,e-.68,e+.68,-d,2.30,2.85);
        b.panel(F::Door,e-.68,e+.68,-d+.02,0,2.30,.08);
        b.add(F::Roof,-w,w,-d,d,2.85,3.05);
        b.panel(wall,-w,w,d-u,3.05,5.90);
        b.panel(wall,-w,w,d-.16,3.05,5.90);
        b.add(wall,-w,-w+.16,d-u,d,3.05,5.90);
        b.add(wall,w-.16,w,d-u,d,3.05,5.90);
        for(double x:{-w*.57,w*.55})
            b.panel(F::Window,x-.9,x+.9,d-u-.036,3.91,5.56,.035);
        b.add(F::Roof,-w-.12,w+.12,d-u-.16,d+.16,5.90,6.08);
        b.panel(F::Trim,-w,w,-d,3.96,4.02,.08);
    } else {
        const bool mixed=p.kind==Kind::MixedUse;
        const double floor0=mixed?3.6:3.78, height=mixed?2.97:3.05;
        const double top=floor0+height*(p.floors-1);
        b.backAndSides(mixed?F::Masonry:F::Window,15.6,11.1,0,top);
        if(mixed){
            b.shop(-14.9,-5.30,-10.70,-11.,F::CafeSign);
            b.shop(5.30,14.9,9.50,-11.,F::StoreSign);
            b.panel(F::Masonry,-15.6,-14.9,-11.1,0,floor0);
            b.panel(F::Masonry,14.9,15.6,-11.1,0,floor0);
            b.panel(F::Window,-5.30,-1.20,-11.,.15,2.62,.08);
            b.panel(F::Window,1.20,5.30,-11.,.15,2.62,.08);
            b.panel(F::Door,-1.20,1.20,-11.,0,2.55,.10);
            b.panel(F::ResidenceSign,-3.3,3.3,-11.22,2.78,3.19,.07);
        } else {
            for(int j=-6;j<6;++j){
                const double x=2.6*j;
                b.panel(j==-1||j==0?F::Door:F::Window,x+.04,x+2.56,-11.,.04,3.3,.06);
                b.panel(F::Trim,x-.04,x+.04,-11.11,0,3.3,.155);
            }
            b.panel(F::OfficeSign,-2.86,2.86,-13.365,3.08,3.60,.065);
            b.panel(F::Trim,-5.4,5.4,-13.3,2.86,3.03,2.30);
        }
        b.panel(mixed?F::Masonry:F::Trim,-15.6,15.6,-11.,3.28,floor0);
        for(int i=1;i<p.floors;++i){
            const double z=floor0+height*(i-1);
            if(mixed){
                double last=-15.6;
                for(double x:{-13.2,-8.9,-5.3,-1.8,1.8,5.3,8.9,13.2}){
                    const bool bay=x== -13.2 || x==13.2;
                    const double w=bay?2.70:1.90;
                    b.panel(F::Masonry,last,x-w*.5,-10.90,z,z+height);
                    b.slit(x,w,-10.90,z,height,F::Masonry,bay?.54:1.04);
                    last=x+w*.5;
                    if(bay){
                        b.add(F::Stone,x-1.55,x+1.55,-12.12,-10.9,z-.20,z);
                        b.panel(F::Trim,x-1.55,x+1.55,-12.12,z+1.01,z+1.07,.06);
                        for(int k=0;k<16;++k)
                            b.panel(F::Trim,x-1.5+.2*k,x-1.47+.2*k,-12.1,z,z+1.01,.035);
                    }
                }
                b.panel(F::Masonry,last,15.6,-10.90,z,z+height);
            }else{
                for(int j=-6;j<6;++j){
                    const double x=2.6*j;
                    b.panel(F::Window,x+.04,x+2.56,-10.90,z+.38,z+height-.15,.06);
                    b.panel(F::Trim,x-.04,x+.04,-11.11,z,z+height,.23);
                }
                b.panel(F::Trim,-15.6,15.6,-10.99,z,z+.38,.19);
            }
        }
        b.add(F::Roof,-15.6,15.6,-10.9,10.9,top,top+.20);
        b.panel(F::Masonry,-15.6,15.6,-10.9,top+.20,top+.68);
        b.add(F::Stone,-3.8,3.8,1.,6.85,top+.20,top+1.54);
        b.add(F::Roof,-4.,4.,.8,7.05,top+1.54,top+1.72);
    }
    return b.parts;
}
}
