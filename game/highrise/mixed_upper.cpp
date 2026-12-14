#include "builder.hpp"
#include "engine/hillside/housing_plan.hpp"

#include <vector>

namespace omg::highrise::build {
namespace {
constexpr double xEdge=15.6, yEdge=10.9, wall=.20;
struct Opening {
    double lo, hi, sill, head;
    bool balcony;
};
}

void Builder::mixedUpperShell() {
    constexpr Rect footprint{-xEdge,-yEdge,xEdge,yEdge};
    for(bool axisX:{true,false}) for(double sign:{-1.,1.}) {
        const double edge=axisX?yEdge:xEdge;
        const double plane=sign*(edge-wall*.5);
        const double span=axisX?xEdge:yEdge-wall;
        const double h=top-z;
        std::vector<Opening> openings;

        for(const auto &u:s.units) {
            if(u.level!=level || sign*(axisX?u.center.y:u.center.x)<0) continue;
            const auto first=static_cast<int>(openings.size());
            int preferred=-1, secondary=-1;
            for(auto id:u.rooms) {
                const auto &r=s.rooms.at(id);
                const double normal=axisX?r.center.y:r.center.x;
                const double halfNormal=axisX?r.half.y:r.half.x;
                if (sign*normal+halfNormal < edge-wall-eps) continue;
                const double t=axisX?r.center.x:r.center.y;
                const double width=2*(axisX?r.half.x:r.half.y);
                const bool living=r.role==home::LIVING_DINING;
                const bool bedroom=r.role==home::MASTER_BEDROOM;
                const bool kitchen=r.role==home::KITCHEN;
                if(!living && !bedroom && !kitchen && (r.role!=home::FLEX || width<1.7)) continue;
                const bool isBalcony=axisX && (living || bedroom);
                const double w=std::min(width-.36,isBalcony?2.85:bedroom?1.8:kitchen?2.05:1.55);
                if(w<.65) continue;
                const double c=std::clamp(t,-span+.12+w*.5,span-.12-w*.5);
                const auto index=static_cast<int>(openings.size());
                openings.push_back({c-w*.5,c+w*.5,bedroom?.92:kitchen?1.22:1.04,h-.25,false});
                if(isBalcony) preferred=index;
                if(kitchen) secondary=index;
            }
            if(axisX) {
                // Every primary elevation unit has a rail-protected projected bay.
                // The kitchen always faces this elevation; when the network's
                // front wing has no external bedroom, use its opening instead.
                const int i=preferred>=first?preferred:secondary;
                if(i>=first) {
                    auto &o=openings[i];
                    o.balcony=true;
                    if(i==preferred) o.sill=.52;
                }
            }
        }
        // The public lounge and stair core have their own narrow punched windows.
        if(axisX) {
            if(sign<0) {
                openings.push_back({-2.95,-.8,.84,h-.25,false});
                openings.push_back({.8,2.95,.84,h-.25,false});
            } else {
                openings.push_back({-1.05,1.05,1.30,h-.25,false});
            }
        }
        std::ranges::sort(openings,{},&Opening::lo);
        auto panel=[&](const char *tag,double lo,double hi,double low,double high,double t=wall) {
            if(hi-lo>eps && high-low>eps)
                add(tag,geo::bar(axisX,plane,lo,hi,t),z+low,z+high,true);
        };
        double last=-span;
        for(const Opening &o:openings) {
            if(o.lo-last < eps) throw std::logic_error("overlapping mixed-use facade openings");
            panel("shop_masonry",last,o.lo,0,h);
            panel("shop_masonry",o.lo,o.hi,0,o.sill-.075);
            panel("shop_sill",o.lo,o.hi,o.sill-.075,o.sill);
            panel("shop_masonry",o.lo,o.hi,o.head,h);
            constexpr double frame=.05;
            panel("shop_trim",o.lo,o.lo+frame,o.sill,o.head);
            panel("shop_trim",o.hi-frame,o.hi,o.sill,o.head);
            panel("shop_trim",o.lo+frame,o.hi-frame,o.sill,o.sill+frame);
            panel("shop_trim",o.lo+frame,o.hi-frame,o.head-frame,o.head);
            const double mid=(o.lo+o.hi)*.5;
            panel("shop_trim",mid-frame*.5,mid+frame*.5,o.sill+frame,o.head-frame);
            panel("shop_pane",o.lo+frame,mid-frame*.5,o.sill+frame,o.head-frame,.022);
            panel("shop_pane",mid+frame*.5,o.hi-frame,o.sill+frame,o.head-frame,.022);
            last=o.hi;
            if(!o.balcony) continue;

            // Guarded exterior ledge: the inset window remains a solid pane.
            // Deck and slab meet at the facade plane with no overlapping volume.
            const double l=o.lo-.18,r=o.hi+.18;
            const auto extent=[&](double lo,double hi,double inner,double outer) {
                return Rect{lo,std::min(sign*inner,sign*outer),hi,std::max(sign*inner,sign*outer)};
            };
            const double outside=edge+1.22;
            add("shop_sill",extent(l,r,edge,outside),z-.20,z,true);
            add("shop_trim",extent(l,r,outside-.066,outside),z+1.01,z+1.07,true);
            for(double x:{l,r-.044}) {
                add("shop_trim",extent(x,x+.044,edge,outside-.066),z+1.01,z+1.07,true);
                for(int j=0;j<6;++j) {
                    const auto p=edge+.08+j*.19;
                    add("shop_trim",extent(x,x+.044,p,p+.03),z,z+1.01,true);
                }
            }
            const int count=static_cast<int>(std::ceil((r-l)/.16));
            for(int j=0;j<count;++j) {
                const auto x=l+(j+.5)*(r-l)/count;
                add("shop_trim",extent(x-.016,x+.016,outside-.055,outside-.011),z,z+1.01,true);
            }
        }
        panel("shop_masonry",last,span,0,h);
    }

    // The slab above each facade supplies the continuous spandrel, without
    // adding a second skin on top of occupied wall or floor volumes.
    if(level+1==s.floors) {
        add("roof",footprint,top,top+.20,true);
        for(double k:{-1.,1.}) {
            add("shop_masonry",geo::bar(true,k*(yEdge-.10),-xEdge,xEdge,.20),top+.20,top+.68,true);
            add("shop_masonry",geo::bar(false,k*(xEdge-.10),-yEdge+.20,yEdge-.20,.20),
                top+.20,top+.68,true);
        }
        add("stone",{-3.8,1.,3.8,6.85},top+.20,top+1.54,true);
        add("roof",{-4.,.8,4.,7.05},top+1.54,top+1.72,true);
    }
}
} // namespace omg::highrise::build
