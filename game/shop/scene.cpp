#include "scene.hpp"
#include "engine/hillside/model/resident_models.hpp"

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace omg::shop {
namespace {
constexpr double roofBottom=3.40, wall=.18;
constexpr double frontSkin=.12, frontSill=.15, frontHead=2.70, entryH=2.38;

inline Rect mask(double x,double y,double w,double d) {return {x-w*.5,y-d*.5,x+w*.5,y+d*.5};}
Point turn(Point p,int q) {
    for(int i=0;i<q;++i) p={-p.y,p.x,p.z};
    return p;
}
Rect turn(Rect r,int q) {
    const auto a=turn(Point{r.x0,r.y0,0},q), b=turn(Point{r.x1,r.y1,0},q);
    return {std::min(a.x,b.x),std::min(a.y,b.y),std::max(a.x,b.x),std::max(a.y,b.y)};
}
void shell(highrise::Scene &s,Type type,int turns) {
    const bool cafe=type==Type::Cafe;
    const char *tone=cafe?"shop_ink":"shop_sage";
    const auto add=[&](const char *tag,Rect r,double low,double high,bool solid=true,bool ground=false,
                       bool facade=false) {
        s.shell.push_back({{(r.x0+r.x1)*.5,(r.y0+r.y1)*.5,(low+high)*.5},
                           {(r.x1-r.x0)*.5,(r.y1-r.y0)*.5,(high-low)*.5},
                           0,tag,solid,ground});
        s.shellLevel.push_back(0); s.facade.push_back(facade);
    };
    const Rect floor{-halfWidth,-halfDepth,halfWidth,halfDepth};
    add(cafe?"floor":"shop_terrazzo",floor,-.22,0,true,true);
    add(cafe?"shop_warm_ceiling":"shop_white_ceiling",floor,roofBottom,eave,true,false);
    // Flat, loadable top plate; parapet/signage below the interface height.
    add("roof",floor,eave,deckTop,true,false);
    add("pavement",{-17.5,-7.40,17.5,-halfDepth},-.22,0,true,true,true);
    add("stone",{-17.5,-7.54,17.5,-7.40},-.22,0,true,true,true);
    add("road",{-17.5,-15.5,17.5,-7.54},-.33,-.125,true,true,true);
    for(double x=-14.;x<=14.;x+=3.5)
        add("shop_marking",mask(x,-11.40,1.25,.083),-.125,-.122,false,false,true);
    add("pavement",{-17.5,-17.3,17.5,-15.5},-.22,0,true,true,true);
    for(int side : {-1,1}) {
        const double x=side*halfWidth;
        auto rect=mask(x+side*.5*2.65,0,2.65,2*halfDepth);
        add("pavement",rect,-.22,0.,true,true,true);
        const auto w=mask(side*(halfWidth-wall*.5),.5*(frontY+rearY),wall,rearY-frontY);
        add("shop_masonry",w,0,roofBottom,true,false,true);
        // Raised brick courses / seam reveals, entirely on the weather side.
        for(int course=0;course<9;++course)
            add("shop_sill",mask(x+side*.012,.16,.025,7.2),.27+.285*course,.284+.285*course,false,false,true);
    }
    add("shop_masonry",mask(0,halfDepth-wall*.5,2*halfWidth,wall),0,roofBottom,true,false,true);
    // Facade cavity, facade portal and glass: separate pane solids and frame,
    // not a single solid plane over the entrance.
    const auto bar=[&](const char *tag,double lo,double hi,double thickness,double z0,double z1,
                       bool solid=true,double y=frontY-frontSkin*.5) {
        add(tag,mask((lo+hi)*.5,y,hi-lo,thickness),z0,z1,solid,false,true);
    };
    const double jamb=.051;
    const double first=entryX-entryWidth*.5, last=entryX+entryWidth*.5;
    const auto windowRun=[&](double lo,double hi) {
        bar(tone,lo,hi,frontSkin,0,frontSill);
        bar(tone,lo,hi,frontSkin,frontHead,roofBottom);
        const auto n=std::max(1,int(std::ceil((hi-lo)/1.67)));
        for(int i=0;i<n;++i) {
            double a=lo+(hi-lo)*i/n, b=lo+(hi-lo)*(i+1)/n;
            bar(tone,a,a+.052,frontSkin,frontSill,frontHead);
            if(i==n-1) bar(tone,b-.052,b,frontSkin,frontSill,frontHead);
            bar("shop_pane",a+.052,i==n-1?b-.052:b,.027,frontSill,frontHead);
        }
    };
    windowRun(-halfWidth,first-jamb);
    windowRun(last+jamb,halfWidth);
    bar(tone,first-jamb,first,frontSkin,0,roofBottom);
    bar(tone,last,last+jamb,frontSkin,0,roofBottom);
    bar(tone,first,last,frontSkin,entryH,entryH+.07);
    bar("shop_pane",first,last,.027,entryH+.07,frontHead);
    bar(tone,first,last,frontSkin,frontHead,roofBottom);
    s.walls.push_back({true,frontY-frontSkin*.5,-halfWidth,halfWidth,frontSkin,0,
                       highrise::WallKind::GlassCurtain,true});
    s.entry={entryX,entryY,0.};
    s.portals.push_back({s.entry,{0,1,0},entryWidth,entryH,highrise::Kind::Entrance,0,-1,-1,0});
    const double right=innerX,left=-innerX;
    s.rooms.push_back({{0,(frontY+rearY)*.5,roofBottom*.5},{innerX,(rearY-frontY)*.5,roofBottom*.5},
                       highrise::Lobby,0,0});
    if(!cafe) {
        constexpr double t=.15;
        const double lo=backdoorX-backdoorWidth*.5, hi=backdoorX+backdoorWidth*.5;
        add("innerwall",{backroomX-t*.5,backroomY-t*.5,backroomX+t*.5,rearY},0.,roofBottom);
        add("innerwall",mask((backroomX+t*.5+lo)*.5,backroomY,lo-backroomX-t*.5,t),0.,roofBottom);
        add("innerwall",mask((right+hi)*.5,backroomY,right-hi,t),0.,roofBottom);
        add("frame",mask(backdoorX,backroomY,backdoorWidth,t),2.14,2.23);
        add("innerwall",mask(backdoorX,backroomY,backdoorWidth,t),2.23,roofBottom);
        s.rooms.push_back({{(backroomX+right)*.5,(backroomY+rearY)*.5,roofBottom*.5},
                           {(right-backroomX)*.5,(rearY-backroomY)*.5,roofBottom*.5},
                           highrise::Pantry,0,1});
        s.portals.push_back({{backdoorX,backroomY,0},{0,1,0},backdoorWidth,2.14,highrise::Kind::Interior,0,-1,0,1});
    }
    // Backlit sign, recessed canopy and metal rain-drip highlight.
    bar("shop_canopy",left,right,.80,2.70,2.80,false,-4.30);
    bar("shop_trim",left,right,.039,2.72,2.79,false,-4.719);
    bar(cafe?"shop_cafe_sign":"shop_store_sign",-2.66,2.66,.094,2.94,3.37,false,-4.005);
    bar(tone,-2.78,-2.66,.143,2.91,3.40,false,-3.999);
    bar(tone,2.66,2.78,.143,2.91,3.40,false,-3.999);
    for(double x : {-3.70,-2.45,.70,2.42,3.72})
        add("luminous",mask(x,-4.30,.28,.107),2.680,2.70,false,false,true);
    // Flush bright strip in the store; warm downlights and three pendant
    // shades over the cafe seating, all finish above walking clearance.
    for(double x : {-3.05,0.,3.05}) for(double y : {-2.50,0.,2.45}) {
        if(!cafe && x>2.30 && y>2.06) continue;
        if(cafe && y<1. && x!=0.) {
            add("shop_trim",mask(x,y,.039,.039),2.98,roofBottom,false);
            add("shop_cafe_shade",mask(x,y,.32,.30),2.87,2.98,false);
            add("luminous",mask(x,y,.235,.22),2.857,2.87,false);
            s.lights.push_back({x,y,2.83});
        } else {
            add("luminous",mask(x,y,cafe?.97:1.83,.095),roofBottom-.033,roofBottom,false);
            s.lights.push_back({x,y,roofBottom-.15});
        }
    }
    if(!cafe) {
        add("luminous",mask(3.42,2.96,.86,.13),roofBottom-.032,roofBottom,false);
        s.lights.push_back({3.42,2.96,roofBottom-.15});
    }

    if(turns==0) return;
    for(auto &b:s.shell) {
        b.center=turn(b.center,turns);
        if(b.walkable) { if(turns%2) std::swap(b.half.x,b.half.y); }
        else b.yaw+=turns*std::numbers::pi*.5;
    }
    for(auto &def:s.walls) {
        const auto a=turn(def.axisX?Point{def.lo,def.plane,0}:Point{def.plane,def.lo,0},turns),
                   b=turn(def.axisX?Point{def.hi,def.plane,0}:Point{def.plane,def.hi,0},turns);
        def.axisX=a.y==b.y;
        def.plane=def.axisX?a.y:a.x;
        def.lo=def.axisX?std::min(a.x,b.x):std::min(a.y,b.y);
        def.hi=def.axisX?std::max(a.x,b.x):std::max(a.y,b.y);
    }
    for(auto &r:s.rooms) {
        r.center=turn(r.center,turns);
        if(turns%2) std::swap(r.half.x,r.half.y);
    }
    for(auto &p:s.portals) {p.center=turn(p.center,turns);p.inward=turn(p.inward,turns);}
    s.entry=turn(s.entry,turns);
    for(auto &l:s.lights) l=turn(l,turns);
}
} // namespace
void Layout::put(const char *asset,double x,double y,double w,double d,double h,double yaw,
                 double base,bool solid) {
    if(!(w>0 && d>0 && h>0 && std::isfinite(x+y+w+d+h+yaw+base)))
        throw std::invalid_argument("invalid shop component");
    if (scorer) {
        if (solid) {
            const double gap=y-frontY-.5*(std::abs(std::sin(yaw))*w+std::abs(std::cos(yaw))*d);
            scorer->clearance -= std::max(0.,.85-gap)*std::max(0.,h-.95);
            scorer->circulation += .04*std::clamp(std::abs(x-entryX)-.5*w,0.,2.);
        }
        return;
    }
    props.push_back({{{x,y,base+h*.5},{w*.5,d*.5,h*.5},yaw,asset,solid,false},asset,0,0});
}

dit::LayoutScorer measure_tokens(Type type,std::span<const float> tokens) {
    namespace c=highrise::commercial;
    std::array<std::byte,4096> space{};
    std::pmr::monotonic_buffer_resource scratch(space.data(),space.size(),std::pmr::null_memory_resource());
    Layout trial(&scratch);
    trial.clear.reserve(16);
    trial.reach.reserve(32);
    dit::LayoutScorer metrics;
    trial.scorer=&metrics;
    if(type==Type::Cafe) furnishCafe(trial,c::decode(tokens));
    else furnishStore(trial,c::decode(tokens));
    return metrics;
}

void sample_tokens(dit::NetworkLease &network,Type type,std::uint64_t seed,Tokens &samples) {
    namespace c=highrise::commercial;
    const auto condition=c::condition(type==Type::Cafe?c::Room::Cafe:c::Room::ConvenienceStore,
                                     2*innerX,rearY-frontY,entryX/innerX,-1,0,1);
    network.sample(condition,seed,samples,{&type,[](void *ptr,std::span<const float> candidate) {
        return measure_tokens(*static_cast<Type *>(ptr),candidate).score();
    }});
}

Shop generate(Type type,std::uint64_t seed,const std::filesystem::path &assets,
              const std::filesystem::path &weights,int frontageSide) {
    if((type!=Type::Store && type!=Type::Cafe) || frontageSide<0 || frontageSide>3)
        throw std::invalid_argument("invalid shop type or frontage side");
    Shop result;
    auto &s=result.scene;
    s.mode=type==Type::Cafe?highrise::Mode::Apartment:highrise::Mode::Office;
    s.seed=seed;
    s.floors=1;
    s.shopFrontage=frontageSide;
    result.upper={{0,0,deckTop},2*halfWidth,2*halfDepth,frontageSide};
    shell(s,type,frontageSide);
    namespace c=highrise::commercial;
    dit::NetworkLease network(weights.empty()?assets/"highrise"/"commercial"/"commercial.bin":weights);
    Tokens samples{};
    sample_tokens(network,type,seed,samples);
    Layout layout;
    ++s.callsCommercial;
    const auto tokens=c::decode(samples);
    if(type==Type::Cafe) furnishCafe(layout,tokens);
    else furnishStore(layout,tokens);
    for(auto &p:layout.props) {
        p.box.center=turn(p.box.center,frontageSide);
        p.box.yaw+=frontageSide*std::numbers::pi*.5;
    }
    for(auto &r:layout.clear) r=turn(r,frontageSide);
    for(auto &p:layout.reach) p=turn(p,frontageSide);
    s.props=std::move(layout.props);
    result.clear.assign(layout.clear.begin(),layout.clear.end());
    result.reach.assign(layout.reach.begin(),layout.reach.end());
    return result;
}
}
