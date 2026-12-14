#include "builder.hpp"
#include "engine/hillside/furnish/layout.hpp"
#include "engine/hillside/housing_walls.hpp"

namespace omg::highrise::build {
namespace {
namespace h=omg::home;
namespace l=omg::layout;

// Replace the detached house's *private* staircase with wet services; the
// building already supplies a common core. Recover the full width of the
// quiet wing for one master, removing any redundant study divider and leaf.
// Everything remains in the fitted Stage A coordinate frame up to instancing.
h::Floor flat(const h::Program &program, const std::array<float,112> &features) {
    auto rooms=h::project_ground(program,features).floor[0];
    rooms.rooms[0].type=h::BATHROOM;
    rooms.rooms[3].type=h::FLEX;
    rooms.rooms[4].type=h::CLOSET;
    auto &bed=rooms.rooms[5];
    bed.type=h::MASTER_BEDROOM;
    if (rooms.rooms[6].type==h::FLEX) {
        const auto extra=rooms.rooms[6];
        const double lo=std::min(bed.x-bed.w*.5,extra.x-extra.w*.5);
        const double hi=std::max(bed.x+bed.w*.5,extra.x+extra.w*.5);
        bed.x=(lo+hi)*.5;
        bed.w=hi-lo;
        rooms.rooms.pop_back();
        for(auto &p:rooms.doors) {
            if(p.a==6) p.a=5;
            if(p.b==6) p.b=5;
        }
        std::erase_if(rooms.doors,[](auto &p) { return p.a==p.b; });
    }
    if(rooms.rooms.size()!=rooms.doors.size())
        throw std::logic_error("apartment conversion lost its spanning tree");
    return rooms;
}
Rect bounds(const h::Room &r) {
    return {r.x-r.w*.5,r.y-r.d*.5,r.x+r.w*.5,r.y+r.d*.5};
}
std::vector<geo::Wall> partitions(const h::Floor &f,int level) {
    const double w=f.outer.w*.5,d=f.outer.d*.5;
    std::vector<geo::Wall> walls{
        {true,-d+.10,-w,w,.2,level,{}},{true,d-.10,-w,w,.2,level,{}},
        {false,-w+.10,-d+.2,d-.2,.2,level,{}},{false,w-.10,-d+.2,d-.2,.2,level,{}}};
    for(const auto &r:f.rooms) for(const auto &t:f.rooms) {
        auto a=bounds(r),b=bounds(t);
        for(bool x:{true,false}) {
            const auto low=x?a.y1:a.x1,high=x?b.y0:b.x0;
            if(std::abs(high-low-.15)>eps) continue;
            double lo=x?std::max(a.x0,b.x0):std::max(a.y0,b.y0);
            double hi=x?std::min(a.x1,b.x1):std::min(a.y1,b.y1);
            if(hi-lo>eps) walls.push_back({x,(low+high)*.5,lo,hi,.15,level,{}});
        }
    }
    h::close_junctions(f,walls,level);
    return walls;
}
} // namespace

void Builder::apartment(Unit &u) {
    const auto centre=u.center;
    const double sign=centre.y>0 ? 1. : -1.;
    auto Y=[&](double v) { return centre.y+sign*v; };
    const auto offset=(u.seed&1?1.:-1.)*(.91+.07*double((u.seed>>1)%10));
    const h::Program program{11.4,9.5,7.2,offset};
    std::array<float,112> layout{};
    a->sample(h::condition(program),u.seed,layout);
    ++s.callsA;
    const auto f=flat(program,layout);
    for(const auto &r:f.rooms) {
        u.rooms.push_back(static_cast<std::uint32_t>(room(r.type,centre.x+r.x,Y(r.y),r.w,r.d)));
        lamp(centre.x+r.x,Y(r.y),r.type==h::LIVING_DINING?1.12:.56,.28);
    }
    for(const auto &d:f.doors)
        s.portals.push_back({{centre.x+d.x,Y(d.y),z},{d.nx,sign*d.ny,0},d.width,2.17,
            d.a<0?Kind::Apartment:Kind::Interior,level,u.id,d.a<0?hall:static_cast<int>(u.rooms.at(d.a)),
            static_cast<int>(u.rooms.at(d.b))});

    // Back and outer edge are the building's curtain wall, not an opaque
    // wall laid across the windows. Interior unit edges are non-glazed.
    const auto walls=partitions(f,level);
    std::vector<bool> cut(f.doors.size(),false);
    for(const auto &w:walls) {
        if(w.thickness>.16) {
            if(w.axis_x && w.pos>0) continue;
            if(!w.axis_x && w.pos*centre.x>0) continue;
        }
        int door=-1;
        for(std::size_t i=0;i<f.doors.size();++i) {
            const auto &p=f.doors[i];
            if(w.axis_x!=(p.ny!=0) || std::abs(w.pos-(w.axis_x?p.y:p.x))>eps) continue;
            const double t=w.axis_x?p.x:p.y;
            if(t<=w.lo || t>=w.hi) continue;
            if(cut[i] || door>=0) throw std::logic_error("duplicated apartment aperture");
            cut[i]=true;
            door=static_cast<int>(u.portal+i);
        }
        if(w.axis_x) {
            // The exterior mullion consumes .20 m of the hallway end wall.
            const double ll = w.thickness>.16 && centre.x<0?w.lo+.20:w.lo;
            const double hh = w.thickness>.16 && centre.x>0?w.hi-.20:w.hi;
            partition(true,Y(w.pos),centre.x+ll,centre.x+hh,w.thickness,door);
        } else {
            partition(false,centre.x+w.pos,std::min(Y(w.lo),Y(w.hi)),std::max(Y(w.lo),Y(w.hi)),
                      w.thickness,door);
        }
    }
    if(std::ranges::find(cut,false)!=cut.end()) throw std::logic_error("apartment door missed wall");

    for(std::size_t i=0;i<f.rooms.size();++i) {
        const auto &r=f.rooms[i];
        l::Room cell{r.x,r.y,r.w,r.d,z,r.type,{}};
        cell.tall_threshold=tallFurnitureHeight;
        const auto rBounds=bounds(r);
        // Apartment local +Y points out of the building on either mirrored wing.
        const double side = f.outer.w*.5-.2, back = f.outer.d*.5-.2;
        if (centre.x<0 && rBounds.x0 <= -side+eps) cell.tall_clearance[0]=curtainClearance;
        if (centre.x>0 && rBounds.x1 >=  side-eps) cell.tall_clearance[1]=curtainClearance;
        if (rBounds.y1 >= back-eps) cell.tall_clearance[3]=curtainClearance;
        for(const auto &d:f.doors) if(d.a==int(i) || d.b==int(i)) {
            const double direction=d.b==int(i)?1.:-1.;
            const auto nx=d.nx*direction,ny=d.ny*direction;
            const auto x=nx?r.x-nx*r.w*.5:d.x;
            const auto y=ny?r.y-ny*r.d*.5:d.y;
            // Reuse the deeper landing reserve at the apartment threshold so
            // the player can clear the full width of a swinging entry leaf.
            cell.doors.push_back({x,y,nx,ny,d.width,d.a<0});
        }
        std::array<float,648> tokens{};
        b->sample(l::condition(cell),derive(u.seed,level,static_cast<int>(i)),tokens);
        ++s.callsB;
        auto decoded=l::decode(cell,tokens);
        auto valid=l::validate(cell,decoded.items);
        if(!valid.ok) throw std::logic_error("apartment: "+valid.reason);
        for(const auto &p:decoded.items) {
            const auto name=l::registry[p.cat].name;
            s.props.push_back({{{centre.x+p.x,Y(p.y),p.z+p.h*.5},{p.w*.5,p.d*.5,p.h*.5},
                std::atan2(-p.fx,sign*p.fy),name,!p.non_blocking,false},name,level,u.rooms[i]});
        }
    }
}
} // namespace omg::highrise::build
