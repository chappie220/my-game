#include "engine/settlement/balcony.hpp"
#include "game/settlement/walkable_facade.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>
#include <optional>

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

    void storefront(double lo,double hi,double entry,double half,F sign,double top,double pier=.21) const {
        constexpr double head=2.64;
        door(entry,half,head);
        auto display=[&](double a,double b) {
            panel(F::Stone,a,b,0,.19,-.035,.235);
            lights(a,b,.19,head,int(std::ceil((b-a)/1.51)),true);
        };
        panel(F::Stone,lo,lo+pier,0,head,-.048,.248);
        panel(F::Stone,hi-pier,hi,0,head,-.048,.248);
        display(lo+pier,entry-half);
        display(entry+half,hi-pier);
        panel(F::Masonry,lo,hi,head,top);
        // Projecting fascia, recessed soffit, and a drip edge above the sign.
        panel(F::Trim,lo,hi,head,head+.11,-.64,.64);
        panel(F::Stone,lo+.08,hi-.08,head-.032,head,-.58,.51);
        panel(F::Trim,lo,hi,2.75,3.31,-.51,.51);
        panel(sign,lo+.16,hi-.16,2.79,3.27,-.58,.07);
        panel(F::Trim,lo,hi,3.31,3.37,-.63,.63);
    }

    void balcony(double x,double half,double z,double top,double setback,double reach=1.21) const {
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
        panel(F::Stone,lo-.20,hi+.20,z-.18,z,-reach,reach-setback);
        panel(F::Stone,lo-.20,hi+.20,z-.20,z-.18,.02-reach,.055);
        city::balconyGuard(lo-.20,hi+.20,reach,[&](const city::GuardMember &m) {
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

// The replacement core has a single public frontage per parcel. Party
// walls stay blind; a projecting service wing gets only high clerestories.
enum class Elevation { Frontage, Rear, Service, Gable };

void punched(Wall wall,F finish,Elevation face,const city::CityStyle &s,
             double lo,double hi,double z,double top,bool office=false) {
    if(face==Elevation::Gable) {
        wall.panel(finish,lo,hi,z,top);
        return;
    }
    const bool service=face==Elevation::Service;
    const bool front=face==Elevation::Frontage;
    const double length=hi-lo;
    const double module=office ? s.bay+1.18 : s.bay+.54;
    const int count=service ? 2 : std::max(1,int(std::round(length/module)));
    const double pitch=length/count;
    const double ratio=office ? (front?.61:.48) : (front?.416+.008*s.rhythm:.432);
    const double width=service ? 1.75 : std::min(office?2.54:2.08,pitch*ratio);
    const double sill=service ? 1.22 : (office?.73:.74)+(front?0.:.11)+.03*s.rhythm;
    double last=lo;
    for(int j=0;j<count;++j) {
        const double x=lo+(j+.5)*pitch;
        wall.panel(finish,last,x-width*.5,z,top);
        wall.bay(finish,x-width*.5,x+width*.5,z,top,z+sill);
        if(office && front && (j+s.rhythm)%2==0)
            wall.panel(F::Trim,x-width*.5-.14,x-width*.5-.05,z+.18,top-.16,-.29,.29);
        last=x+width*.5;
    }
    wall.panel(finish,last,hi,z,top);
}

Elevation returnWall(const city::CityStyle &s,double x) {
    return (x>0)==((s.key&1)!=0) ? Elevation::Gable : Elevation::Service;
}

void podium(Parts& parts,bool mixed,double floor0,const std::optional<city::CityStyle> &style={}) {
    const Wall ground{parts,-11.};
    if(mixed) {
        const Wall shops{parts,-11.,false,F::Storefront};
        const double pier=style?.55:.21;
        shops.storefront(-14.9,-5.30,-10.70,.75,F::CafeSign,floor0,pier);
        shops.storefront(5.30,14.9,9.50,.75,F::StoreSign,floor0,pier);
        ground.storefront(-5.30,5.30,0,1.20,F::ResidenceSign,floor0,style?.90:.21);
        ground.panel(F::Stone,-15.6,-14.9,0,floor0);
        ground.panel(F::Stone,14.9,15.6,0,floor0);
    } else {
        ground.door(0,1.20,2.82);
        ground.panel(F::Stone,-1.20,1.20,2.82,floor0);
        if(style) {
            punched(ground,F::Stone,Elevation::Frontage,*style,-15.6,-1.2,0,floor0,true);
            punched(ground,F::Stone,Elevation::Frontage,*style,1.2,15.6,0,floor0,true);
        } else {
            ground.curtain(-15.60,-1.20,0,floor0,6);
            ground.curtain(1.20,15.60,0,floor0,6);
        }
        ground.panel(F::Trim,-5.4,5.4,2.86,3.03,-2.30,2.30);
        ground.panel(F::OfficeSign,-2.86,2.86,3.03,3.55,-2.34,.076);
    }
    if(style) {
        // Retail payloads seal service and stock rooms on all three returns.
        punched({parts,11.},F::Stone,mixed?Elevation::Gable:Elevation::Rear,
                *style,-15.6,15.6,0,floor0,!mixed);
        for(double x:{-15.6,15.6})
            punched({parts,x,true},F::Stone,mixed?Elevation::Gable:returnWall(*style,x),
                    *style,-10.8,10.8,0,floor0);
        return;
    }
    const auto baseGlass=mixed?F::Storefront:F::Window;
    Wall{parts,11.,false,baseGlass}.row(F::Stone,-15.6,15.6,0,floor0,8,1.04);
    for(double x:{-15.6,15.6})
        Wall{parts,x,true,baseGlass}.row(F::Stone,-10.8,10.8,0,floor0,6,1.04);

}

void tower(Parts& parts,const Parcel& p) {
    const bool mixed=p.kind==Kind::MixedUse;
    const double floor0=mixed?3.6:3.78, height=mixed?2.97:3.05;
    podium(parts,mixed,floor0);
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

void house(Parts& parts,const Parcel& p,const std::optional<city::CityStyle> &style={}) {
    const auto s=p.seed;
    const double w=(11.+.05*double(s%10))*.5,d=(9.25+.05*double((s*17)%6))*.5;
    const double e=(s%2?1.:-1.)*(s%7==0?3.45:.9+.08*double((s*7)%10));
    const double u=7.15+.025*double((s*23)%5);
    const auto wall=p.style=="rural_cabin"?F::Wood:F::Masonry;
    box(parts,F::Stone,-w,w,-d,d,-.42,0);
    const Wall front{parts,-d};
    // Keep the entrance exactly aligned to the occupied house program.
    auto wing=[&](double lo,double hi) {
        if(style) {
            punched(front,wall,Elevation::Frontage,*style,lo,hi,0,2.85);
            front.panel(F::Stone,lo,hi,0,.37,-.06,.06);
        } else front.row(wall,lo,hi,0,2.85,1,1.02);
    };
    wing(-w,e-.68);
    wing(e+.68,w);
    front.door(e,.68,2.30);
    front.panel(wall,e-.68,e+.68,2.30,2.85);
    box(parts,F::Roof,-w,w,-d,d,2.85,3.05);
    for(int level=0;level<2;++level) {
        const double z=3.05*level, y=level?d-u:-d;
        if(style) {
            punched({parts,d},wall,Elevation::Rear,*style,-w,w,z,z+2.85);
            for(double x:{-w,w})
                punched({parts,x,true},wall,returnWall(*style,x),*style,
                        y+thickness,d-thickness,z,z+2.85);
            continue;
        }
        Wall{parts,d}.row(wall,-w,w,z,z+2.85,3,1.06);
        for(double x:{-w,w})
            Wall{parts,x,true}.row(wall,y+thickness,d-thickness,z,z+2.85,2,.98);
    }
    const auto upper=style && style->rhythm%2 ? F::Wood : wall;
    if(style) punched({parts,d-u},upper,Elevation::Frontage,*style,-w,w,3.05,5.90);
    else Wall{parts,d-u}.row(upper,-w,w,3.05,5.90,3,.86);
    if(style) {
        // Match the three occupied stoop treads, including their buried plinth.
        box(parts,F::Stone,e-.87,e+.87,-d-.55,-d,-.82,-.015);
        box(parts,F::Stone,e-.87,e+.87,-d-.96,-d-.55,-.82,-.14);
        box(parts,F::Stone,e-.87,e+.87,-d-1.35,-d-.96,-.82,-.255);
        const double half=1.03+.17*style->rhythm;
        const double reach=.70+.22*style->crown;
        front.panel(F::Trim,e-half,e+half,2.47,2.57,-reach,reach);
        for(double side:{-1.,1.}) {
            const auto x=e+side*.78;
            front.panel(F::Wood,x-.06,x+.06,2.33,2.47,-reach*.83,reach*.83);
        }
    }
    box(parts,F::Roof,-w-.12,w+.12,d-u-.16,d+.16,5.90,6.08);
    if (style) {
        const double cap=6.08+.12*(1+style->crown);
        box(parts,F::Stone,-w,w,d-u,d-u+.18,6.08,cap);
        if (style->crown%2) {
            box(parts,F::Stone,-w+.7,-w+1.4,d-1.1,d-.4,6.08,7.02);
            box(parts,F::Trim,-w+.62,-w+1.48,d-1.18,d-.32,7.02,7.15);
        }
        if(style->balcony%2) {
            front.panel(F::Wood,-w,w,3.05,3.83,.04,.11);
            front.panel(F::Stone,-w,w,3.83,3.94,.015,.16);
            return;
        }
    }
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

city::CityStyle facadeStyle(const Parcel &p,city::Id place) {
    using P=city::Program;
    switch(p.kind) {
        case Kind::HillsideHouse: return city::cityStyle(place,p.id,P::house);
        case Kind::MixedUse: return city::cityStyle(place,p.id,P::apartment);
        case Kind::HighRise: return city::cityStyle(place,p.id,P::office);
        case Kind::Store:
        case Kind::Cafe: return city::cityStyle(place,p.id,P::shop);
    }
    std::unreachable();
}

city::Lettering lettering(const Parcel &p,city::Id place,Finish sign) {
    constexpr std::u32string_view names[][4]{
        {U"BEAN AND LEAF",U"PECAN BAKERY",U"WILLOW TEA",U"ROAST HOUSE"},
        {U"MARIGOLD CAFE",U"BAY KITCHEN",U"FERN BISTRO",U"LOTUS DINER"},
        {U"STEAM TEA",U"ORCHARD BAKE",U"OLIVE CAFE",U"CLOUD COFFEE"},
        {U"LINDEN BOOKS",U"CEDAR PHARMACY",U"FRESH GROCERY",U"LAVENDER FLORIST"},
        {U"GROVE MARKET",U"RIVER CLINIC",U"PEARL DESIGN",U"FIELD GOODS"},
        {U"HARVEST MART",U"IRIS FLOWERS",U"MAPLE BOOKS",U"SAGE PHARMACY"},
        {U"THE TERRACES",U"RIVER COURT",U"ALDER HOUSE",U"THE PINES"},
        {U"HAVEN COURT",U"OAK RESIDENCE",U"LAUREL HOUSE",U"THE GARDENS"},
        {U"CIVIC DESIGN",U"VERTEX PLAZA",U"ASH STUDIO",U"DELTA OFFICES"}
    };
    constexpr glm::vec3 colors[]{
        {.24f,.043f,.027f}, {.022f,.103f,.092f}, {.05f,.083f,.18f}, {.13f,.047f,.083f},
        {.18f,.087f,.041f}, {.029f,.06f,.067f}, {.081f,.138f,.049f}, {.025f,.119f,.184f}
    };
    // Separate retail collections for freestanding, arterial and local bays.
    const unsigned district=p.kind!=Kind::MixedUse ? 0u : p.origin.y>0 ? 1u : 2u;
    const auto row=[&]() -> unsigned {
        if(sign==F::CafeSign) return district;
        if(sign==F::StoreSign) return district+3;
        if(sign==F::ResidenceSign) return district+5;
        assert(sign==F::OfficeSign);
        return 8;
    }();
    const auto key=city::derive(place,1280+row,p.id);
    return {names[row][key%4],colors[(key>>9)%8]};
}

namespace {
void shade(Parts &parts,double plane,double lo,double hi,unsigned rhythm) {
    const Wall wall{parts,plane};
    const auto start=parts.size();
    const double reach=.78+.19*rhythm;
    wall.panel(F::Wood,lo,hi,2.55,2.60,-reach,reach);
    wall.panel(F::Trim,lo,hi,2.47,2.60,-reach-.05,.05);
    const int bays=int((hi-lo)/(.48+.1*rhythm));
    for(int k=0;k<=bays;++k) {
        const auto x=lo+(hi-lo-.048)*k/bays;
        wall.panel(F::Trim,x,x+.048,2.51,2.55,-reach,reach);
    }
    for(auto i=start;i<parts.size();++i) parts[i].awning=true;
}

// Louvres, recessed doorways and cantilevered slabs track the same bay pitch.
void residential(Wall wall,const city::CityStyle &s,int floor,double z,double top) {
    const int count=int(std::round(31.2/(s.bay+.46)));
    const double pitch=31.2/count;
    double last=-15.6;
    for(int j=0;j<count;++j) {
        const bool end=j==0 || j==count-1;
        const bool deck=s.balcony==0 ? (j+floor)%3==0 :
                        s.balcony==1 ? end : s.balcony==2 && (j%3==1);
        const double x=-15.6+(j+.5)*pitch;
        const double half=deck?std::min(1.32,pitch*.28):pitch*(.205+.005*s.rhythm);
        wall.panel(F::Masonry,last,x-half,z,top);
        if(deck) {
            const bool inset=s.balcony==1;
            Wall bay=wall;
            if(inset) {
                bay.plane+=.69;
                for(double side:{-1.,1.}) {
                    const double a=x+side*(half+.077);
                    wall.panel(F::Stone,a-.077,a+.077,z,top,.2,.69);
                }
            }
            bay.balcony(x,half,z,top,floor==1?.1:0.,inset?1.03:1.21);
        } else {
            wall.bay(F::Masonry,x-half,x+half,z,top,z+.77+.03*s.rhythm);
            if(s.rhythm==1 || (s.rhythm==2 && end))
                wall.panel(F::Wood,x-half-.17,x-half-.05,z,top,-.34,.34);
        }
        last=x+half;
    }
    wall.panel(F::Masonry,last,15.6,z,top);
    if(s.balcony==3)
        wall.panel(F::Stone,-15.6,15.6,z-.13,z,-.82,.72);
}

void rooftop(Parts &parts,const city::CityStyle &s,double x,double y,double z) {
    roof(parts,x,y,z,.23+.12*s.crown);
    const double base=z+.20;
    const double side=s.key&1 ? 1. : -1.;
    const double cx=side*x*.39;
    const double cy=s.crown<2 ? y*.39 : -y*.39;
    if(x>8) {
        // Stair headhouse with shade strip, separate from condenser bank.
        box(parts,F::Stone,cx-3,cx+3,cy-2,cy+2,base,base+1.49);
        box(parts,F::Roof,cx-3.15,cx+3.15,cy-2.13,cy+2.13,base+1.49,base+1.63);
        for(int i=-2;i<=2;++i)
            box(parts,F::Trim,cx+i-.38,cx+i+.38,cy-2.06,cy-2.,base+.84,base+1.28);
    }
    const unsigned count=x>8 ? 2+s.crown : 1;
    for(unsigned i=0;i<count;++i) {
        double a=-cx-.71,b=(double(i)-.5*(count-1))*1.74;
        box(parts,F::Stone,a,a+1.42,b-.69,b+.69,base,base+.54);
        for(int k=0;k<6;++k)
            box(parts,F::Trim,a+.12,a+1.30,b-.57+.21*k,b-.47+.21*k,base+.54,base+.60);
    }
    if(x>8 && s.rhythm%2) {
        box(parts,F::Trim,-3.,3.,-cy-.86,-cy+.86,base,base+.22);
        for(int i=-2;i<=2;++i)
            box(parts,F::Window,1.14*i-.53,1.14*i+.53,-cy-.72,-cy+.72,base+.22,base+.29);
    }
}
}

std::vector<FacadePart> exterior(const Parcel &p,city::Id place) {
    Parts parts;
    const auto s=facadeStyle(p,place);
    if(p.kind==Kind::HillsideHouse) {
        house(parts,p,s);
    } else if(p.kind==Kind::Cafe || p.kind==Kind::Store) {
        Wall{parts,-3.9,false,F::Storefront}.storefront(-4.8,4.8,-.60,.75,p.kind==Kind::Cafe?F::CafeSign:F::StoreSign,3.52,.63);
        Wall{parts,3.9}.panel(F::Masonry,-4.8,4.8,0,3.52);
        for(double x:{-4.8,4.8})
            Wall{parts,x,true}.panel(F::Masonry,-3.7,3.7,0,3.52);
        shade(parts,-3.9,-4.48,4.48,s.rhythm);
        rooftop(parts,s,4.8,3.9,3.52);
    } else {
        const bool mixed=p.kind==Kind::MixedUse;
        const double lobby=mixed?3.6:3.78,h=mixed?2.97:3.05;
        podium(parts,mixed,lobby,s);
        if(mixed) {
            shade(parts,-11.,-14.76,-5.46,s.rhythm);
            shade(parts,-11.,5.46,14.76,(s.rhythm+2)%4);
        }
        for(int i=1;i<p.floors;++i) {
            const double z=lobby+h*(i-1);
            if(mixed) residential({parts,-10.9},s,i,z,z+h);
            for(int face=mixed?1:0;face<4;++face) {
                const bool side=face>=2;
                const Wall wall{parts,(face%2?1.:-1.)*(side?15.6:10.9),side};
                const double span=side?10.7:15.6;
                const auto role=side ? returnWall(s,wall.plane) :
                    face==0 ? Elevation::Frontage : Elevation::Rear;
                punched(wall,F::Masonry,role,s,-span,span,z,z+h,!mixed);
            }
            ring(parts,F::Stone,15.695,10.995,mixed?z-.145:z+.025,.12,.095);
        }
        rooftop(parts,s,15.6,10.9,lobby+h*(p.floors-1));
    }
    return parts;
}
}
