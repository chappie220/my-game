#pragma once
#include "scene.hpp"
#include <algorithm>
#include <cmath>
#include <string_view>
#include <tuple>

namespace omg::highrise::wall_socket {

inline bool framedArt(std::string_view tag) {
    return tag=="wall_art_landscape" || tag=="wall_art_study";
}

// Horizontal SAT with vertical slab separation. Pitch is conservatively
// enclosed in a taller/deeper prism, so even an angled object is excluded.
inline bool overlaps(const Box &a,const Box &b) {
    auto expand=[](const Box &q) {
        const double c=std::abs(std::cos(q.pitch)),s=std::abs(std::sin(q.pitch));
        return Point{q.half.x,c*q.half.y+s*q.half.z,s*q.half.y+c*q.half.z};
    };
    const auto h=expand(a),j=expand(b);
    constexpr double e=1e-7;
    if(std::abs(a.center.z-b.center.z)>=h.z+j.z-e) return false;
    const double x=b.center.x-a.center.x,y=b.center.y-a.center.y;
    if(std::max(std::abs(x),std::abs(y))>=h.x+h.y+j.x+j.y) return false;
    const double ca=std::cos(a.yaw),sa=std::sin(a.yaw),cb=std::cos(b.yaw),sb=std::sin(b.yaw);
    const double c=std::abs(ca*cb+sa*sb),s=std::abs(ca*sb-sa*cb);
    return std::abs(x*ca+y*sa)<h.x+c*j.x+s*j.y-e &&
           std::abs(y*ca-x*sa)<h.y+s*j.x+c*j.y-e &&
           std::abs(x*cb+y*sb)<j.x+c*h.x+s*h.y-e &&
           std::abs(y*cb-x*sb)<j.y+s*h.x+c*h.y-e;
}

// The partition planner may split one uninterrupted solid run at a
// T-junction. Rejoin only touching, coplanar solid spans of equal thickness,
// never across an aperture, a window, or onto a different wall policy.
inline std::vector<WallSegment> solidRuns(const std::vector<WallSegment> &walls,int level) {
    std::vector<WallSegment> runs;
    for(const auto &w:walls)
        if(w.level==level && w.kind==WallKind::SolidInterior && !w.no_tall_wall_furniture)
            runs.push_back(w);
    std::ranges::sort(runs,[](const auto &a,const auto &b) {
        return std::tie(a.axisX,a.plane,a.thickness,a.lo,a.hi)<
               std::tie(b.axisX,b.plane,b.thickness,b.lo,b.hi);
    });
    std::size_t count=0;
    for(const auto &w:runs) {
        if(count) {
            auto &r=runs[count-1];
            if(r.axisX==w.axisX && r.plane==w.plane && r.thickness==w.thickness && w.lo<=r.hi+1e-7) {
                r.hi=std::max(r.hi,w.hi);
                continue;
            }
        }
        runs[count++]=w;
    }
    runs.resize(count);
    return runs;
}

inline bool backed(const Box &frame,const WallSegment &wall,int level) {
    if(wall.level!=level || wall.kind!=WallKind::SolidInterior || wall.no_tall_wall_furniture)
        return false;
    const double fx=-std::sin(frame.yaw),fy=std::cos(frame.yaw);
    const double normal=wall.axisX?fy:fx;
    const double t=wall.axisX?frame.center.x:frame.center.y;
    const double n=wall.axisX?frame.center.y:frame.center.x;
    const double gap=(n-wall.plane)*normal-wall.thickness*.5-frame.half.y;
    return std::abs(normal)>.99999 && gap>=-1e-7 && gap<=.006 &&
        t-frame.half.x>=wall.lo+.08-1e-7 && t+frame.half.x<=wall.hi-.08+1e-7;
}

inline bool nearDoorSweep(const Box &frame,const Portal &portal,int level) {
    if(portal.level!=level || frame.center.z-frame.half.z>=portal.center.z+portal.height ||
            frame.center.z+frame.half.z<=portal.center.z) return false;
    // Both hinge and swing choices are covered: during a quarter turn
    // every point remains between the two jambs along the tangent, up to
    // its closed leaf/handle thickness. Normal travel is at most one
    // full leaf width plus that same thickness.
    const auto transverse=portal.width*.5+.10, along=portal.width+.10;
    const Box sweep{{portal.center.x,portal.center.y,portal.center.z+portal.height*.5},
                   {portal.inward.y?transverse:along,portal.inward.x?transverse:along,portal.height*.5},
                   0,{},false,false};
    return overlaps(frame,sweep);
}

} // namespace omg::highrise::wall_socket
