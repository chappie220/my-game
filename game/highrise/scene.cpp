#include "builder.hpp"
#include "planet_office.hpp"
#include "game/settlement/planet_bays.hpp"

namespace omg::highrise {
void officeFacade(Scene &s,int level,const city::CityStyle &style) {
    namespace w=settlement::walkable;
    const double z=altitude(s,level), h=height(s,level);
    const double edge=level?10.9:11.;
    const double top=h-.20; // The floor plate owns the last 20 cm.
    const double head=h-w::lintel;
    auto elevation=[&](bool axisX,double plane,double lo,double hi,w::Elevation role) {
        const double sign=plane<0?-1.:1.;
        auto bar=[&](const char *tag,double a,double b,double low,double high,
                     double inset=0.,double thickness=.20) {
            const auto r=home::geo::bar(axisX,plane-sign*(inset+thickness*.5),a,b,thickness);
            const auto p=r.center();
            s.shell.push_back({{p.x,p.y,z+(low+high)*.5},{r.width()*.5,r.depth()*.5,(high-low)*.5},
                               0,tag,true,false});
            s.shellLevel.push_back(level);
            s.facade.push_back(true);
        };
        auto segment=[&](double l,double r,WallKind kind) {
            s.walls.push_back({axisX,plane-sign*.10,l,r,.20,level,kind,true});
        };
        double last=lo;
        auto pier=[&](double end) {
            bar("extwall",last,end,0,top);
            segment(last,end,WallKind::SolidExterior);
        };
        w::openingRun(role,style,lo,hi,true,[&](double l,double r,double sill,bool fin) {
            pier(l);
            segment(l,r,WallKind::GlassCurtain);
            bar("extwall",l,r,0,sill-.075);
            bar("stone",l,r,sill-.075,sill,-.076,.276);
            bar("extwall",l,r,head,top);
            if(fin) bar("trim",l-.14,l-.05,.18,top,-.29,.29);
            last=r;
            constexpr double jamb=w::rebate;
            bar("trim",l,l+jamb,sill,head,.072,.124);
            bar("trim",r-jamb,r,sill,head,.072,.124);
            l+=jamb;
            r-=jamb;
            bar("trim",l,r,sill,sill+jamb,.072,.124);
            bar("trim",l,r,head-jamb,head,.072,.124);
            bar("trim",(l+r)*.5-.024,(l+r)*.5+.024,sill+jamb,head-jamb,.047,.103);
            bar("curtain",l,r,sill+jamb,head-jamb,.15,.024);
        });
        pier(hi);
        // Retain the double-leaf street portal and its full swept clearance.
        if(!level && role==w::Elevation::Frontage && hi<0) {
            const auto &entry=s.portals.front();
            bar("extwall",-entry.width*.5,entry.width*.5,entry.height,top);
        }
    };
    if(level) elevation(true,-edge,-15.6,15.6,w::Elevation::Frontage);
    else {
        const double jamb=s.portals.front().width*.5;
        elevation(true,-edge,-15.6,-jamb,w::Elevation::Frontage);
        elevation(true,-edge,jamb,15.6,w::Elevation::Frontage);
    }
    elevation(true,edge,-15.6,15.6,w::Elevation::Rear);
    for(double x:{-15.6,15.6})
        elevation(false,x,-edge+.20,edge-.20,w::returnWall(style,x));
}
} // namespace omg::highrise

namespace omg::highrise::build {
namespace {
constexpr geo::Stair fire{{0,4.8},{0,-1}};
constexpr Rect footprint{-15.6,-10.9,15.6,10.9};
constexpr std::array<double,2> liftX{-2.5,2.5};
} // namespace

Builder::Builder(const std::filesystem::path &assets, Mode mode, const std::filesystem::path &weights)
    : commercial(weights.empty()?assets/"highrise"/"commercial"/"commercial.bin":weights) {
    s.mode = mode;
    if (mode==Mode::Apartment) {
        a = std::make_unique<Network>(assets/"hillside"/"a"/"dit_fp32.bin");
        b = std::make_unique<Network>(assets/"hillside"/"b"/"dit_fp32.bin");
    }
}

void Builder::lamp(double x, double y, double w, double d) {
    add("luminous",{x-w*.5,y-d*.5,x+w*.5,y+d*.5},top-.028,top,false,false,false);
    s.lights.push_back({x,y,top-.13});
}

// A framed opening is a void in a physical panel, not a texture. Divided
// glazing uses the same boxed panes for the renderer and the collision world.
void Builder::partition(bool axisX, double plane, double lo, double hi, double thickness,
                        int portal, bool glass, bool outside) {
    if (outside && glass)
        s.walls.push_back({axisX,plane,lo,hi,thickness,level,WallKind::GlassCurtain,true});
    auto bar = [&](const char *tag, double a0, double a1, double t, double low, double high) {
        add(tag,geo::bar(axisX,plane,a0,a1,t),z+low,z+high,outside);
    };
    auto run = [&](double ll, double hh) {
        if (hh-ll<=eps) return;
        if (!outside)
            s.walls.push_back({axisX,plane,ll,hh,thickness,level,
                glass ? WallKind::InteriorGlazing : WallKind::SolidInterior,false});
        if (!glass) {
            bar("innerwall",ll,hh,thickness,0,top-z);
            return;
        }
        const char *skin = outside ? "curtain" : "glazing";
        const double h = top-z;
        const double sill = !outside ? .085 : !level ? .17 : s.mode==Mode::Apartment ? .70 : .26;
        const double head = h - (outside ? .27 : .055);
        const int n=std::max(1,static_cast<int>(std::ceil((hh-ll)/1.52)));
        const double step = (hh-ll)/n;
        if (step<.14) { bar("trim",ll,hh,thickness,0,h); return; }
        bar(outside ? "spandrel" : "trim",ll,hh,thickness,0,sill);
        bar(outside ? "spandrel" : "trim",ll,hh,thickness,head,h);
        for(int i=0;i<n;++i) {
            const double x0=ll+i*step, x1=x0+step;
            bar("trim",x0, x0+.046, thickness,sill,head);
            if (i+1==n) bar("trim",x1-.046,x1,thickness,sill,head);
            const double r=x1-(i+1==n?.046:0.);
            if (outside && !level) {
                bar(skin,x0+.046,r,.022,sill,2.59);
                bar("trim",x0+.046,r,thickness,2.59,2.64);
                bar(skin,x0+.046,r,.022,2.64,head);
            } else {
                bar(skin,x0+.046,r,.022,sill,head);
            }
        }
    };
    if(portal<0) { run(lo,hi); return; }
    const auto &p=s.portals.at(static_cast<std::size_t>(portal));
    const double c=axisX?p.center.x:p.center.y;
    const double l=c-p.width*.5, r=c+p.width*.5, h=p.height;
    constexpr double jamb=.042;
    if(l-jamb<lo-eps || r+jamb>hi+eps) throw std::logic_error("door outside wall");
    run(lo,l-jamb); run(r+jamb,hi);
    bar("frame",l-jamb,l,thickness,0,h);
    bar("frame",r,r+jamb,thickness,0,h);
    bar("frame",l-jamb,r+jamb,thickness,h,h+.065);
    bar(glass?(outside?"curtain":"glazing"):"innerwall",l-jamb,r+jamb,glass?.022:thickness,h+.065,top-z);
}

void Builder::street() {
    s.entry={0,-11,0};
    s.portals.push_back({s.entry,{0,1,0},2.4,2.55,Kind::Entrance,0,-1,-1,hall});
    add("path",{-55,-16.0,55,-11.1},-.25,0,true,true);
    add("stone",{-55,-16.24,55,-16.0},-.25,0,true,true);
    add("road",{-55,-26.24,55,-16.24},-.35,-.13,true,true);
    add("stone",{-55,-26.48,55,-26.24},-.25,0,true,true);
    add("path",{-55,-36,55,-26.48},-.25,0,true,true);
    for(int i=-10; i<=10; ++i)
        add("extwall",{i*5.-1.20,-21.30,i*5.+1.20,-21.18},-.13,-.126,true,false,false);
    if(!s.mixedUse) for(double k:{-1.,1.}) {
        const double x=k*11.55;
        add("stone",{x-1.72,-14.87,x+1.72,-13.96},0,.44,true);
        add("timber",{x-1.76,-14.90,x+1.76,-13.93},.44,.51,true);
        for(double offset:{-1.4,1.4})
            s.props.push_back({{{x+offset,-14.41,1.05},{.18,.18,.54},0,"plant",true,false},
                               "plant",0,static_cast<std::uint32_t>(hall)});
    }
    add("path",{-55,11.1,55,36},-.25,0,true,true);
    for(double k:{-1.,1.}) {
        auto x=k*15.6;
        add("path",{std::min(x,55*k),-11.1,std::max(x,55*k),11.1},-.25,0,true,true);
    }
    if(s.mixedUse) {
        add("soffit",{-2.77,-11.99,2.77,-11.10},2.71,2.84,true,false,false);
        add("mixed_entry_sign",{-2.71,-12.03,2.71,-11.99},2.89,3.29,true,false,false);
        add("frame",{1.57,-11.145,1.69,-11.100},1.06,1.27,true,false,false);
        add("luminous",{1.60,-11.151,1.66,-11.145},1.19,1.21,true,false,false);
        for(double x:{-1.6,0.,1.6})
            add("luminous",{x-.28,-11.81,x+.28,-11.66},2.69,2.71,true,false,false);
        return;
    }
    add("soffit",{-5.4,-13.3,5.4,-11.1},2.86,3.03,true);
    add("feature",{-5.4,-13.36,5.4,-13.3},2.86,3.08,true);
    add("sign",{-2.86,-13.365,2.86,-13.3},3.08,3.60,true);
    for(double x:{-4.5,4.5}) {
        add("stone",{x-.20,-13.1,x+.20,-12.7},0,2.86,true);
        add("luminous",{x-.04,-13.112,x+.04,-13.1},.4,2.62,true,false,false);
    }
    for(double x:{-2.4,0.,2.4})
        add("luminous",{x-.50,-12.57,x+.50,-12.45},2.825,2.86,true,false,false);
}

void Builder::shell(const std::optional<city::CityStyle> &front) {
    if(front) officeFacade(s,level,*front);
    const double y=level ? 10.8 : 11.;
    const double edge=y+.1;
    for(double sign:{-1.,1.}) {
        if(!front) {
            const int door=sign<0 && !level?0:-1;
            partition(true,sign*y,-15.6,15.6,.20,door,true,true);
            partition(false,sign*15.5,-y+.1,y-.1,.20,-1,true,true);
        }
        // Continuous raised slab nose / recessed shadow reveal, and a second
        // screen of vertical sun fins on the principal curtain walls.
        const double v=sign*(edge+.085);
        add("extwall",geo::bar(true,v,-15.78,15.78,.17),top,top+.20,true);
        if(!level)
            add("soffit",geo::bar(true,sign*11.,-15.6,15.6,.20),top,top+.20,true);
        add("extwall",geo::bar(false,sign*15.69,-edge,edge,.18),top,top+.20,true);
        if(level && !front) {
            for(double x:{-15.43,-12.65,-9.9,-7.15,-4.4,4.4,7.15,9.9,12.65,15.43})
                add(s.mode==Mode::Apartment?"timber":"trim",geo::bar(true,sign*(edge+.123),x-.071,x+.071,.246),z,top,true);
            // A warm vertical spine breaks the modular glass curtain at the core.
            for(int j=-4;j<=4;++j) {
                const double x=.845*j;
                add("feature",geo::bar(true,sign*(edge+.061),x-.037,x+.037,.122),z,top,true);
            }
        }
    }
    if(level+1==s.floors) {
        add("roof",footprint,top,top+.20,true);
        for(double k:{-1.,1.}) {
            add("spandrel",geo::bar(true,k*10.81,-15.6,15.6,.18),top+.20,top+.79,true);
            add("spandrel",geo::bar(false,k*15.51,-10.72,10.72,.18),top+.20,top+.79,true);
        }
        add("stone",{-3.8,1.,3.8,6.85},top+.20,top+1.67,true);
        add("roof",{-4.,.8,4.,7.05},top+1.67,top+1.85,true);
    }
}

void Builder::core() {
    auto &c=s.cores.emplace_back();
    c.stair={fire.center.x,fire.center.y,z};
    c.half={3.7,2.55,height(s,level)*.5};
    const auto stairRoom=room(Stairwell,0,4.05,2.4,4.9);
    int door=static_cast<int>(s.portals.size());
    s.portals.push_back({{0,1.5,z},{0,1,0},1.20,2.20,Kind::Fire,level,-1,hall,stairRoom});
    partition(true,1.5,-1.35,1.35,.20,door);
    add("exit",{-.36,1.379,.36,1.4},z+2.32,z+2.50);
    add("innerwall",{-1.35,6.40,1.35,6.55},z,top);
    for(double x:{-1.275,1.275})
        add("innerwall",geo::bar(false,x,1.60,6.40,.15),z,top);
    lamp(0,2.28,.7,.23);

    // Subtract the three actual holes before placing any slab pieces.
    std::vector<Rect> deck{level ? footprint : Rect{-15.6,-11.1,15.6,11.1}};
    auto cut=[&](Rect h) {
        auto i=std::ranges::find_if(deck,[&](auto part) {
            return part.has({h.x0,h.y0},-eps) && part.has({h.x1,h.y1},-eps);
        });
        if(i==deck.end()) throw std::logic_error("shaft not contained by floor plate");
        const auto pieces=geo::slab_pieces(*i,h);
        deck.erase(i);
        deck.insert(deck.end(),pieces.begin(),pieces.end());
    };
    if(level) cut(geo::stair_rect(fire));
    for(std::size_t i=0;i<2;++i) {
        const double x=liftX[i];
        c.lifts[i]={x,1.5,z};
        if(level) cut({x-.99,1.6,x+.99,3.75});
        add("innerwall",{x-1.14,3.75,x+1.14,3.9},z,top);
        for(double k:{-1.,1.}) {
            const double y=x+k*1.065;
            add("innerwall",{y-.075,1.6,y+.075,3.75},z,top);
            const auto u=x+k*.905;
            add("stone",{u-.235,1.475,u+.235,1.6},z,top);
            const auto v=x+k*.64;
            add("frame",{v-.03,1.433,v+.03,1.6},z,z+2.25);
            const auto w=x+k*.307;
            add("lift",{w-.303,1.50,w+.303,1.56},z,z+2.25);
            add("trim",{w-.303,1.56,w+.303,1.60},z,z+2.25);
        }
        add("frame",{x-.67,1.433,x+.67,1.6},z+2.25,z+2.31);
        add("stone",{x-.67,1.475,x+.67,1.6},z+2.31,top);
        add("button",{x+.77,1.455,x+.87,1.475},z+1.02,z+1.28);
        add("trim",{x-.12,1.455,x+.12,1.475},z+2.36,z+2.55);
        // 7-segment floor indicator above each elevator fascia.
        constexpr int masks[]={0x06,0x5b,0x4f,0x66,0x6d,0x7d};
        constexpr Rect segments[]={{-.025,.067,.025,.076},{.025,.005,.034,.067},{.025,-.067,.034,-.005},
            {-.025,-.076,.025,-.067},{-.034,-.067,-.025,-.005},{-.034,.005,-.025,.067},{-.025,-.005,.025,.005}};
        for(int j=0;j<7;++j) if(masks[level]&(1<<j)) {
            auto r=segments[j];
            add("luminous",{x+r.x0,1.45,x+r.x1,1.455},z+2.455+r.y0,z+2.455+r.y1,false,false,false);
        }
    }
    for(auto part:deck) add(level?"floor":"stone",part,z-.2,z,true,true);

    if(level+1<s.floors) {
        const auto steps=geo::treads(fire);
        const double rise=height(s,level)/18;
        for(int i=0;i<17;++i) {
            const double t=z+(i+1)*rise;
            add("stair",steps[i].tread,std::max(z,t-.225),t,false,true);
        }
        for(double side:{-1.,1.}) {
            const double u=.125*side;
            const double slope=rise/.25;
            // Touch the rail underside at the uphill edge of the square post.
            const double cap=.96-.02*std::hypot(1.,slope)-.014*slope;
            for(int i=0;i<8;++i) {
                const double t=z+(side<0?0:9)*rise+(i+.5)*rise;
                const double y=side<0?3.2+(i+.5)*.25:5.2-(i+.5)*.25;
                add("rail",{u-.014,y-.014,u+.014,y+.014},t+.5*rise,t+cap);
                const double e=.5*std::hypot(.25,rise);
                add("rail",{u-.019,y-e,u+.019,y+e},t+.94,t+.98,false,false,true,-side*std::atan2(rise,.25));
            }
        }
    } else { // stop the upper landing from opening onto the missing up-flight
        add("rail",{-1.2,3.143,-.052,3.187},z+.98,z+1.034);
        for(int i=0;i<=9;++i) {
            const auto x=-1.175+i*.12;
            add("rail",{x-.012,3.15,x+.012,3.18},z,z+.98);
        }
    }
}

void Builder::storey(const std::filesystem::path &assets, const std::filesystem::path &weights,
                     const std::optional<city::CityStyle> &front) {
    z=altitude(s,level);
    top=z+height(s,level)-.20;
    hall=level?room(Corridor,0,0,30.8,2.8):
        s.mixedUse?room(Lobby,0,-4.74,10.0,12.28):room(Lobby,0,-4.75,30.8,12.3);
    if(!level) street();
    if(!s.mixedUse) shell(front);
    core();
    if(s.mixedUse && !level) { mixedGround(assets,weights); return; }
    for(double x:{-13.5,-9.9,-6.,-2.5,0.,2.5,6.,9.9,13.5})
        lamp(x,0,1.45,.18);
    if(!level) { lobby(); return; }
    for(int i=0;i<4;++i) {
        const int id=static_cast<int>(s.units.size());
        const double x=i%2?bay:-bay, y=i<2?depth:-depth;
        auto &u=s.units.emplace_back(Unit{level,id,derive(s.seed,level,i),s.portals.size(),
                                         {x,y,z},{5.5,4.55,(top-z)*.5},{}});
        if(s.mode==Mode::Apartment) apartment(u);
        else office(u);
    }
    // Front window lounge with a pair of opposed upholstered reading bays.
    const int lounge=room(Lounge,0,-6.15,8.4,9.1);
    lamp(0,-5.6,1.6,.6);
    for(double k:{-1.,1.}) {
        auto put=[&](const char *asset,double x,double y,double w,double d,double h,double yaw) {
            s.props.push_back({{{x,y,z+h*.5},{w*.5,d*.5,h*.5},yaw,asset,true,false},asset,
                               level,static_cast<std::uint32_t>(lounge)});
        };
        put("sofa",k*2.97,-6.,2.18,.90,.84,k*std::acos(-1.)*.5);
        put("coffee_table",k*1.53,-6.,1.06,.56,.42,k*std::acos(-1.)*.5);
        put("plant",k*3.55,-9.5,.36,.36,1.08,0);
    }
    if(s.mixedUse) mixedUpperShell();
}
} // namespace omg::highrise::build

namespace omg::highrise {
static Scene buildScene(Mode mode,int floors,std::uint64_t seed,const std::filesystem::path &assets,
                        const std::filesystem::path &commercialWeights,bool mixedUse,
                        const std::optional<city::CityStyle> &front) {
    if(mixedUse && ((floors<3 || floors>5) || mode!=Mode::Apartment))
        throw std::invalid_argument("mixed use requires three to five floors with apartments above");
    if(!mixedUse && (floors<4 || floors>6)) throw std::invalid_argument("highrise needs 4 to 6 floors");
    build::Builder b(assets,mode,commercialWeights);
    b.s.seed=seed;
    b.s.floors=floors;
    b.s.mixedUse=mixedUse;
    for(;b.level<floors;++b.level) b.storey(assets,commercialWeights,front);
    return std::move(b.s);
}

Scene generate(Mode mode,int floors,std::uint64_t seed,const std::filesystem::path &assets,const std::filesystem::path &commercialWeights,bool mixedUse) {
    return buildScene(mode,floors,seed,assets,commercialWeights,mixedUse,std::nullopt);
}

Scene planetOffice(int floors,std::uint64_t seed,const std::filesystem::path &assets,
                   const std::filesystem::path &weights,const city::CityStyle &front) {
    return buildScene(Mode::Office,floors,seed,assets,weights,false,front);
}
} // namespace omg::highrise
