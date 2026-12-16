#include "engine/settlement/balcony.hpp"
#include "game/settlement/walkable_facade.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>

namespace omg::settlement::walkable {
namespace {
using F=Finish;
using Parts=std::vector<FacadePart>;
constexpr double thickness=.20;

void box(Parts& parts,F f,double x0,double x1,double y0,double y1,double z0,double z1) {
    assert(x0<x1 && y0<y1 && z0<z1);
    parts.push_back({{(x0+x1)*.5,(y0+y1)*.5,(z0+z1)*.5},
                     {(x1-x0)*.5,(y1-y0)*.5,(z1-z0)*.5},f});
}

// A wall is addressed by distance along its face, elevation and inset
// measured into the building. Only front and rear walls own the corners.
struct Wall {
    Parts& parts;
    double plane;
    bool side=false;
    F glass=F::Window;

    void panel(F f,double lo,double hi,double z,double top,double inset=0,double depth=thickness) const {
        const double a=plane<0?plane+inset:plane-inset-depth;
        if(side) box(parts,f,a,a+depth,lo,hi,z,top);
        else box(parts,f,lo,hi,a,a+depth,z,top);
    }

    // The outer wall stops at the jambs. Glazing is set behind the metal
    // rebate. The return surfaces and projecting sill cast real shadows.
    void lights(double lo,double hi,double z,double top,int panes,bool transom=false) const {
        constexpr double jamb=.058;
        panel(F::Trim,lo,lo+jamb,z,top,.072,.124);
        panel(F::Trim,hi-jamb,hi,z,top,.072,.124);
        lo+=jamb;
        hi-=jamb;
        panel(F::Trim,lo,hi,z,z+jamb,.072,.124);
        panel(F::Trim,lo,hi,top-jamb,top,.072,.124);
        const double pitch=(hi-lo)/panes;
        for(int k=1;k<panes;++k) {
            const double x=lo+pitch*k;
            panel(F::Trim,x-.024,x+.024,z+jamb,top-jamb,.047,.103);
        }
        if(transom) panel(F::Trim,lo,hi,top-.47,top-.42,.030,.086);
        panel(glass,lo,hi,z+jamb,top-jamb,.15,.024);
    }

    void bay(F wall,double lo,double hi,double z,double top,double sill) const {
        panel(wall,lo,hi,z,sill-.075);
        panel(F::Stone,lo,hi,sill-.075,sill,-.076,.276);
        panel(wall,lo,hi,top-.30,top);
        lights(lo,hi,sill,top-.30,2);
    }

    void row(F wall,double lo,double hi,double z,double top,int bays,double sill) const {
        const double pitch=(hi-lo)/bays;
        const double width=std::min(2.38,.63*pitch);
        double last=lo;
        for(int k=0;k<bays;++k) {
            const double x=lo+pitch*(k+.5);
            panel(wall,last,x-width*.5,z,top);
            bay(wall,x-width*.5,x+width*.5,z,top,z+sill);
            last=x+width*.5;
        }
        panel(wall,last,hi,z,top);
    }

    void curtain(double lo,double hi,double z,double top,int bays) const {
        panel(F::Stone,lo,hi,z,z+.36);
        panel(F::Trim,lo,hi,top-.16,top,-.026,.226);
        const double pitch=(hi-lo)/bays;
        for(int i=0;i<bays;++i)
            lights(lo+i*pitch,lo+(i+1)*pitch,z+.36,top-.16,2,true);
    }

    void door(double x,double half,double h) const {
        panel(F::Trim,x-half,x-half+.062,0,h,.012,.18);
        panel(F::Trim,x+half-.062,x+half,0,h,.012,.18);
        panel(F::Trim,x-half+.062,x+half-.062,h-.066,h,.012,.18);
        panel(glass==F::Storefront?glass:F::Door,x-half+.062,x+half-.062,0,h-.066,.118,.055);
        panel(F::Trim,x-.028,x+.028,.128,h-.066,.043,.075);
        panel(F::Trim,x-half+.062,x+half-.062,0,.128,.028,.09);
        for(double direction:{-1.,1.}) {
            const double handle=x+direction*.119;
            panel(F::Trim,handle-.016,handle+.016,.84,1.53,-.025,.037);
            for(double at:{.89,1.45})
                panel(F::Trim,handle-.014,handle+.014,at,at+.032,.012,.106);
        }
    }

    void storefront(double lo,double hi,double entry,double half,F sign,double top) const {
        constexpr double head=2.64;
        door(entry,half,head);
        auto display=[&](double a,double b) {
            panel(F::Stone,a,b,0,.19,-.035,.235);
            lights(a,b,.19,head,int(std::ceil((b-a)/1.51)),true);
        };
        panel(F::Stone,lo,lo+.21,0,head,-.048,.248);
        panel(F::Stone,hi-.21,hi,0,head,-.048,.248);
        display(lo+.21,entry-half);
        display(entry+half,hi-.21);
        panel(F::Masonry,lo,hi,head,top);
        // Projecting fascia, recessed soffit, and a drip edge above the sign.
        panel(F::Trim,lo,hi,head,head+.11,-.64,.64);
        panel(F::Stone,lo+.08,hi-.08,head-.032,head,-.58,.51);
        panel(F::Trim,lo,hi,2.75,3.31,-.51,.51);
        panel(sign,lo+.16,hi-.16,2.79,3.27,-.58,.07);
        panel(F::Trim,lo,hi,3.31,3.37,-.63,.63);
    }

    void balcony(double x,double half,double z,double top,double setback) const {
        const double lo=x-half,hi=x+half,head=top-.30;
        panel(F::Masonry,lo,hi,head,top);
        for(double jamb:{lo,hi-.07})
            panel(F::Trim,jamb,jamb+.07,z,head,.048,.152);
        panel(F::Trim,lo+.07,hi-.07,z,z+.026,0,.20);
        panel(F::Trim,lo+.07,hi-.07,head-.07,head,.048,.152);
        panel(F::Patio,lo+.07,hi-.07,z+.026,head-.07,.15,.024);
        panel(F::Trim,x-.042,x+.042,z+.026,head-.07,.038,.112);
        panel(F::Trim,x+.105,x+.143,z+.84,z+1.46,-.022,.038);
        for(double h:{.88,1.38})
            panel(F::Trim,x+.105,x+.143,z+h,z+h+.038,.016,.134);

        // The shopfront below the first slab projects 10 cm past the tower.
        panel(F::Stone,lo-.20,hi+.20,z-.18,z,-1.21,1.21-setback);
        panel(F::Stone,lo-.20,hi+.20,z-.20,z-.18,-1.19,.055);
        city::balconyGuard(lo-.20,hi+.20,1.21,[&](const city::GuardMember &m) {
            panel(F::Trim,m.left,m.right,z+m.base,z+m.top,-m.front,m.front-m.back);
        });
    }
};

void ring(Parts& parts,F f,double x,double y,double z,double h,double width) {
    for(double s:{-1.,1.}) {
        const double dx=s*(x-width*.5),dy=s*(y-width*.5);
        box(parts,f,-x,x,dy-width*.5,dy+width*.5,z,z+h);
        box(parts,f,dx-width*.5,dx+width*.5,-y+width,y-width,z,z+h);
    }
}

void roof(Parts& parts,double x,double y,double z,double parapet) {
    box(parts,F::Roof,-x,x,-y,y,z,z+.20);
    ring(parts,F::Masonry,x,y,z+.20,parapet,.18);
    ring(parts,F::Stone,x+.084,y+.084,z+.20+parapet,.086,.32);
    ring(parts,F::Trim,x+.052,y+.052,z,.061,.052);
}

void apartmentFront(Wall wall,double z,double top,double setback) {
    double last=-15.6;
    for(double x:{-13.2,-8.9,-5.3,-1.8,1.8,5.3,8.9,13.2}) {
        const bool balcony=std::abs(x)==13.2;
        const double half=balcony?1.35:.95;
        wall.panel(F::Masonry,last,x-half,z,top);
        if(balcony) wall.balcony(x,half,z,top,setback);
        else wall.bay(F::Masonry,x-half,x+half,z,top,z+1.04);
        last=x+half;
    }
    wall.panel(F::Masonry,last,15.6,z,top);
}

void tower(Parts& parts,const Parcel& p) {
    const bool mixed=p.kind==Kind::MixedUse;
    const double floor0=mixed?3.6:3.78, height=mixed?2.97:3.05;
    const Wall ground{parts,-11.};
    if(mixed) {
        const Wall shops{parts,-11.,false,F::Storefront};
        shops.storefront(-14.9,-5.30,-10.70,.75,F::CafeSign,floor0);
        shops.storefront(5.30,14.9,9.50,.75,F::StoreSign,floor0);
        ground.storefront(-5.30,5.30,0,1.20,F::ResidenceSign,floor0);
        ground.panel(F::Stone,-15.6,-14.9,0,floor0);
        ground.panel(F::Stone,14.9,15.6,0,floor0);
    } else {
        ground.door(0,1.20,2.82);
        ground.panel(F::Stone,-1.20,1.20,2.82,floor0);
        ground.curtain(-15.60,-1.20,0,floor0,6);
        ground.curtain(1.20,15.60,0,floor0,6);
        ground.panel(F::Trim,-5.4,5.4,2.86,3.03,-2.30,2.30);
        ground.panel(F::OfficeSign,-2.86,2.86,3.03,3.55,-2.34,.076);
    }
    const auto baseGlass=mixed?F::Storefront:F::Window;
    Wall{parts,11.,false,baseGlass}.row(F::Stone,-15.6,15.6,0,floor0,8,1.04);
    for(double x:{-15.6,15.6})
        Wall{parts,x,true,baseGlass}.row(F::Stone,-10.8,10.8,0,floor0,6,1.04);

    for(int i=1;i<p.floors;++i) {
        const double z=floor0+height*(i-1);
        const Wall front{parts,-10.9}, rear{parts,10.9};
        if(mixed) {
            apartmentFront(front,z,z+height,i==1?.10:0.);
            rear.row(F::Masonry,-15.6,15.6,z,z+height,8,1.04);
        } else {
            front.curtain(-15.6,15.6,z,z+height,12);
            rear.curtain(-15.6,15.6,z,z+height,12);
        }
        for(double x:{-15.6,15.6}) {
            const Wall side{parts,x,true};
            if(mixed) side.row(F::Masonry,-10.7,10.7,z,z+height,6,1.08);
            else side.curtain(-10.7,10.7,z,z+height,8);
        }
        // Keep the spandrel below the threshold, clear of both sliding leaves.
        ring(parts,F::Stone,15.695,10.995,mixed?z-.145:z+.025,.12,.095);
    }
    const double top=floor0+height*(p.floors-1);
    roof(parts,15.6,10.9,top,.48);
    box(parts,F::Stone,-3.8,3.8,1.,6.85,top+.20,top+1.54);
    box(parts,F::Roof,-4.,4.,.8,7.05,top+1.54,top+1.72);
}

void house(Parts& parts,const Parcel& p) {
    const auto s=p.seed;
    const double w=(11.+.05*double(s%10))*.5,d=(9.25+.05*double((s*17)%6))*.5;
    const double e=(s%2?1.:-1.)*(s%7==0?3.45:.9+.08*double((s*7)%10));
    const double u=7.15+.025*double((s*23)%5);
    const auto wall=p.style=="rural_cabin"?F::Wood:F::Masonry;
    box(parts,F::Stone,-w,w,-d,d,-.42,0);
    const Wall front{parts,-d};
    front.row(wall,-w,e-.68,0,2.85,1,1.02);
    front.row(wall,e+.68,w,0,2.85,1,1.02);
    front.door(e,.68,2.30);
    front.panel(wall,e-.68,e+.68,2.30,2.85);
    box(parts,F::Roof,-w,w,-d,d,2.85,3.05);
    for(int level=0;level<2;++level) {
        const double z=3.05*level, y=level?d-u:-d;
        Wall{parts,d}.row(wall,-w,w,z,z+2.85,3,1.06);
        for(double x:{-w,w})
            Wall{parts,x,true}.row(wall,y+thickness,d-thickness,z,z+2.85,2,.98);
    }
    Wall{parts,d-u}.row(wall,-w,w,3.05,5.90,3,.86);
    box(parts,F::Roof,-w-.12,w+.12,d-u-.16,d+.16,5.90,6.08);
    front.panel(F::Trim,-w,w,3.96,4.02,.04,.06);
    for(int k=-6;k<=6;++k)
        front.panel(F::Trim,k*w/6.4-.024,k*w/6.4+.024,3.05,3.96,.05,.04);
}
}

std::vector<FacadePart> exterior(const Parcel &p) {
    Parts parts;
    if(p.kind==Kind::Cafe || p.kind==Kind::Store) {
        Wall{parts,-3.9,false,F::Storefront}.storefront(-4.8,4.8,-.60,.75,p.kind==Kind::Cafe?F::CafeSign:F::StoreSign,3.52);
        Wall{parts,3.9,false,F::Storefront}.row(F::Masonry,-4.8,4.8,0,3.52,3,1.12);
        for(double x:{-4.8,4.8})
            Wall{parts,x,true,F::Storefront}.row(F::Masonry,-3.7,3.7,0,3.52,2,.96);
        roof(parts,4.8,3.9,3.52,.28);
    } else if(p.kind==Kind::HillsideHouse) {
        house(parts,p);
    } else {
        tower(parts,p);
    }
    return parts;
}
}
