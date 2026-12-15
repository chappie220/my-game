#pragma once
#include "game/highrise/scene.hpp"
#include "game/highrise/wall_socket.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace omg::highrise {
namespace validation {
constexpr double eps=1.e-7;
inline void check(bool pass,const char *reason) {
    if(!pass) throw std::runtime_error(reason);
}
// Furniture and partitions are upright. The only pitched pieces are rail
// runs, for which we check a conservative oriented prism enclosing the run.
inline bool intersects(const Box &a,const Box &b) {
    const auto projected=[](const Box &q){
        if(!q.pitch) return q.half;
        double c=std::abs(std::cos(q.pitch)), s=std::abs(std::sin(q.pitch));
        return Point{q.half.x,c*q.half.y+s*q.half.z,s*q.half.y+c*q.half.z};
    };
    const auto ha=projected(a),hb=projected(b);
    if(std::abs(a.center.z-b.center.z)>=ha.z+hb.z-eps) return false;
    const auto dx=b.center.x-a.center.x,dy=b.center.y-a.center.y;
    if(std::max(std::abs(dx),std::abs(dy))>=ha.x+ha.y+hb.x+hb.y) return false;
    const double ca=std::cos(a.yaw),sa=std::sin(a.yaw),cb=std::cos(b.yaw),sb=std::sin(b.yaw);
    const double c=std::abs(ca*cb+sa*sb),s=std::abs(sa*cb-ca*sb);
    return std::abs(dx*ca+dy*sa)<ha.x+c*hb.x+s*hb.y-eps &&
           std::abs(dy*ca-dx*sa)<ha.y+s*hb.x+c*hb.y-eps &&
           std::abs(dx*cb+dy*sb)<hb.x+c*ha.x+s*ha.y-eps &&
           std::abs(dy*cb-dx*sb)<hb.y+s*ha.x+c*ha.y-eps;
}
// All fixed shell components are yaw-free. The separating axes of pitched
// rails and their posts are X plus the two local axes of each YZ rectangle.
inline bool structuralIntersection(const Box &a,const Box &b) {
    if(std::abs(a.center.x-b.center.x)>=a.half.x+b.half.x-eps) return false;
    const double dy=b.center.y-a.center.y,dz=b.center.z-a.center.z;
    if(!a.pitch && !b.pitch)
        return std::abs(dy)<a.half.y+b.half.y-eps && std::abs(dz)<a.half.z+b.half.z-eps;
    const double ca=std::cos(a.pitch),sa=std::sin(a.pitch),cb=std::cos(b.pitch),sb=std::sin(b.pitch);
    const double c=std::abs(ca*cb+sa*sb),s=std::abs(sa*cb-ca*sb);
    return std::abs(dy*ca+dz*sa)<a.half.y+c*b.half.y+s*b.half.z-eps &&
           std::abs(dz*ca-dy*sa)<a.half.z+s*b.half.y+c*b.half.z-eps &&
           std::abs(dy*cb+dz*sb)<b.half.y+c*a.half.y+s*a.half.z-eps &&
           std::abs(dz*cb-dy*sb)<b.half.z+s*a.half.y+c*a.half.z-eps;
}
inline void curtainFurniture(const Scene &s) {
    for(int level=0;level<s.floors;++level)
        check(std::ranges::count_if(s.walls,[&](const WallSegment &wall) {
            return wall.level==level && wall.kind==WallKind::GlassCurtain && wall.no_tall_wall_furniture;
        })==4,"missing facade no-tall-furniture mark");

    for(const auto &p:s.props) {
        if(p.box.half.z*2<tallFurnitureHeight) continue;
        const auto &b=p.box;
        bool backed=false;
        for(const auto &w:s.walls) {
            if(w.level!=p.level) continue;
            const double tier=altitude(w.level);
            if(w.no_tall_wall_furniture) {
                const double inward=w.plane>0?-1.:1.;
                const double normal=w.plane+inward*(w.thickness+curtainClearance)*.5;
                const double tangent=(w.lo+w.hi)*.5, span=(w.hi-w.lo)*.5;
                const Box reserve{{w.axisX?tangent:normal,w.axisX?normal:tangent,tier+height(w.level)*.5},
                    {w.axisX?span:curtainClearance*.5,w.axisX?curtainClearance*.5:span,
                     height(w.level)*.5},0,"curtain reserve",false,false};
                if(intersects(b,reserve)) throw std::runtime_error("blocked curtain: "+p.asset);
            }
            if(w.kind!=WallKind::SolidInterior || w.no_tall_wall_furniture) continue;
            const double fx=-std::sin(b.yaw),fy=std::cos(b.yaw);
            const double n=w.axisX?fy:fx;
            if(std::abs(n)<.999) continue;
            const double coord=w.axisX?b.center.y:b.center.x;
            const double t=w.axisX?b.center.x:b.center.y;
            const double gap=(coord-w.plane)*n-b.half.y-w.thickness*.5;
            backed |= gap>=-eps && gap<=.04+eps && t-b.half.x>=w.lo-eps && t+b.half.x<=w.hi+eps;
        }
        if(p.asset=="bookcase") check(backed,"bookcase not backed by solid interior wall");
    }
}
inline void geometry(const Scene &s) {
    for(std::size_t i=0;i<s.shell.size();++i) {
        auto &a=s.shell[i];
        if(!a.solid) continue;
        check(!a.yaw,"unexpected non-axial shell piece");
        for(std::size_t j=0;j<i;++j) {
            auto &b=s.shell[j];
            if(b.solid && structuralIntersection(a,b))
                throw std::runtime_error("overlap in structure: "+a.material+" vs "+b.material);
        }
    }
    for(std::size_t i=0;i<s.props.size();++i) {
        const auto &p=s.props[i];
        check(s.rooms.at(p.room).level==p.level,"prop assigned to wrong level");
        check(p.box.half.x>0 && p.box.half.y>0 && p.box.half.z>0,"invalid prop dimensions");
        const bool art=wall_socket::framedArt(p.asset);
        if(art) {
            check(s.mode==Mode::Apartment && p.level>0 && !p.box.solid,
                  "wall decor escaped apartment visual scope");
            check(std::ranges::any_of(wall_socket::solidRuns(s.walls,p.level),[&](const WallSegment &w) {
                return wall_socket::backed(p.box,w,p.level);
            }),"art is not backed by an intact solid interior wall");
            for(const auto &portal:s.portals)
                check(!wall_socket::nearDoorSweep(p.box,portal,p.level),"wall art in leaf sweep");
            // Check all others, including props assembled after this room.
            for(std::size_t j=0;j<s.props.size();++j)
                if(j!=i)
                    check(!intersects(p.box,s.props[j].box),"wall art intersects another prop");
        } else if(!p.box.solid) {
            check(p.asset=="rug","incorrectly nonblocking prop");
            continue;
        }
        for(std::size_t j=0;j<i;++j)
            if(s.props[j].box.solid && intersects(p.box,s.props[j].box))
                throw std::runtime_error("overlap: "+p.asset+" vs "+s.props[j].asset);
        for(const auto &q:s.shell)
            if(q.solid && intersects(p.box,q))
                throw std::runtime_error("shell intrusion: "+p.asset+" vs "+q.material);
    }
    for(const auto &d:s.portals) {
        check(d.height>=2.05 && d.width>=.89,"undersized portal");
        check(d.to>=0 && s.rooms.at(d.to).level==d.level,"invalid destination room");
        check((d.from<0 && d.kind==Kind::Entrance) ||
              (d.from>=0 && s.rooms.at(d.from).level==d.level),"invalid source room");
        const Box hole{{d.center.x,d.center.y,d.center.z+d.height*.5},
                       {d.inward.y?d.width*.5:.065,d.inward.x?d.width*.5:.065,d.height*.5},
                       0,"opening",false,false};
        for(const auto &b:s.shell)
            if(b.solid && intersects(hole,b)) throw std::runtime_error("blocked aperture: "+b.material);
        for(const auto &p:s.props)
            if(p.box.solid && intersects(hole,p.box)) throw std::runtime_error("door intersects "+p.asset);
    }
}
} // namespace validation

inline void validate(const Scene &s) {
    using validation::check;
    check(s.floors>=4 && s.floors<=6,"wrong number of floors");
    check(s.cores.size()==std::size_t(s.floors),"missing vertical service");
    check(!s.portals.empty() && s.portals.front().kind==Kind::Entrance,"missing entrance");
    check(s.shellLevel.size()==s.shell.size() && s.facade.size()==s.shell.size(),"missing render group");
    const auto &base=s.cores.front();
    for(int level=0;level<s.floors;++level) {
        auto &c=s.cores.at(level);
        check(c.stair.x==base.stair.x && c.stair.y==base.stair.y && c.stair.z==altitude(s,level)
            && c.half.x==base.half.x && c.half.y==base.half.y,"misaligned stair core");
        for(std::size_t j=0;j<2;++j)
            check(c.lifts[j].x==base.lifts[j].x && c.lifts[j].y==base.lifts[j].y &&
                  c.lifts[j].z==altitude(s,level),"misaligned lift");
        if(level>0) {
            const auto count=std::ranges::count(s.units,level,&Unit::level);
            check(count>=2 && count<=4,"invalid tenant mix");
            const Box cut{{c.stair.x,c.stair.y,c.stair.z-.1},{1.2,1.6,.1},0,"shaft",false,false};
            for(auto &q:s.shell)
                if(q.material=="floor") check(!validation::intersects(q,cut),"blocked slab");
        }
        check(std::ranges::count_if(s.portals,[&](auto &d){
            return d.level==level && d.kind==Kind::Fire;
        })==1,"missing fire door");
    }
    std::size_t interiors=0;
    for(const auto &u:s.units) {
        const auto &p=s.portals.at(u.portal);
        check(p.level==u.level && p.unit==u.id &&
              p.kind==(s.mode==Mode::Office?Kind::Office:Kind::Apartment),"wrong tenant entry");
        check(std::ranges::find(u.rooms,static_cast<std::uint32_t>(p.to))!=u.rooms.end(),
              "entry belongs to a different suite");
        // A successful walk across the entry threshold does not by itself
        // exclude an isolated bedroom. Check all rooms in the projected MST.
        std::vector<bool> reached(s.rooms.size());
        reached.at(p.to)=true;
        for(std::size_t pass=1;pass<u.rooms.size();++pass)
            for(const auto &d:s.portals)
                if(d.kind==Kind::Interior && d.unit==u.id && reached.at(d.from)) reached.at(d.to)=true;
        for(auto id:u.rooms) check(reached.at(id),"isolated room in suite");
        interiors+=u.rooms.size();
        const auto count=[&](const char *name) {
            return std::ranges::count_if(s.props,[&](auto &item) {
                return item.asset==name && std::ranges::find(u.rooms,item.room)!=u.rooms.end();
            });
        };
        if(s.mode==Mode::Apartment) {
            check(count("double_bed")==1 && count("sofa")==1 && count("kitchen_counter")>=1,
                  "apartment missing living/sleeping/cooking group");
        } else {
            const auto role=s.rooms.at(p.to).role;
            if(role==OfficeOpen)
                check(count("office_desk")==16 && count("monitor")==16 &&
                      count("office_chair")==16 && count("divider")==4 && count("bookcase")==1,"broken desk cluster");
            if(role==Meeting)
                check(count("meeting_table")==1 && count("office_chair")==6 && count("bookcase")==2,"broken meeting cluster");
            if(role==Pantry) check(count("pantry")==1 && count("coffee_machine")==1,"broken pantry");
        }
    }
    if(!s.mixedUse) check(std::ranges::count(s.props,"reception",&Prop::asset)==1,"missing lobby reception");
    if(s.mode==Mode::Apartment)
        check(s.callsA==s.units.size() && s.callsB==interiors && s.callsCommercial==(s.mixedUse?2u:1u),"wrong home sampling count");
    else
        check(!s.callsA && !s.callsB && s.callsCommercial==s.units.size()+1,"wrong commercial sampling count");
    if(!s.mixedUse) validation::curtainFurniture(s);
    validation::geometry(s);
}
} // namespace omg::highrise
