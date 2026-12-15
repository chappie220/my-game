#include "game/shop/scene.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace omg::shop {
namespace {
namespace net = highrise::commercial;

// The denoiser returns an unordered set, not fixed table numbers. Project each
// token at most once into a service, seating or planting bay. Complete a missed
// category from an unused slot rather than sacrificing a required function.
struct CafeFit {
    std::span<const Proposal> slots;
    std::array<bool, net::slots> used{};
    Layout &layout;
    Proposal last{};
    Point raw{};

    Point take(int category, Rect bay) {
        std::size_t best = slots.size();
        double cost = 1e30;
        Point result{};
        for (std::size_t i=0; i<slots.size(); ++i) {
            if (used[i]) continue;
            const auto &p = slots[i];
            const double x=innerX*p.x, y=(frontY+rearY)*.5+(rearY-frontY)*.5*p.y;
            const double u = std::clamp(x,bay.x0,bay.x1);
            const double v = std::clamp(y,bay.y0,bay.y1);
            const double loss = (x-u)*(x-u) + (y-v)*(y-v) +
                (p.category==category ? 0. : 180.) + (p.exists>0 ? 0. : 100.) - .15*p.exists;
            if (loss < cost) {
                best=i;
                cost=loss;
                result={u,v,0.};
            }
        }
        if (best==slots.size()) throw std::invalid_argument("incomplete cafe proposals");
        used[best]=true;
        last=slots[best];
        raw={innerX*last.x,(frontY+rearY)*.5+(rearY-frontY)*.5*last.y,0.};
        if(category!=net::COFFEE_BAR_COUNTER && category!=net::PASTRY_DISPLAY)
            layout.match(raw,result,last.category==category && last.exists>0,
                         category==net::CAFE_BOOTH_4X?last.fx:0.);
        return result;
    }
};

constexpr double quarter = std::numbers::pi*.5;
constexpr double roundSize=.78, tableSeat=.71;

void table(Layout &layout, Point p, bool window) {
    // The shelf immediately inside the shopfront is deliberately low: the
    // highest point on the table, including its place setting, is 0.86 m.
    layout.put("cafe_round",p.x,p.y,roundSize,roundSize,.86);
    for (double side : {-1.,1.})
        layout.put("cafe_chair",p.x+side*tableSeat,p.y,.49,.54,.87,side*quarter);
    // Approach the pair from the open aisle, not through its occupied centre.
    layout.reach.push_back({p.x,p.y+(window ? .82 : .91),0.});
}
} // namespace

void furnishCafe(Layout &layout,std::span<const Proposal> proposals) {
    if (proposals.size()!=net::slots) throw std::invalid_argument("cafe requires 24 slots");
    CafeFit fit{proposals,{},layout};
    constexpr double barWidth=4.50, displayWidth=1.67, counterDepth=.80;
    constexpr double join=(barWidth+displayWidth)*.5+.012;
    constexpr double line=rearY-counterDepth*.5-.025;
    const auto bar=fit.take(net::COFFEE_BAR_COUNTER,{-.95,line,-.15,line});
    const auto rawBar=fit.raw;
    const auto predictedBar=fit.last;
    const auto pastry=fit.take(net::PASTRY_DISPLAY,{join-.95,line,join-.15,line});
    // Closest equal-weight projection onto one continuous counter run. Its
    // back is fixed to the solid service wall, never to the front glazing.
    const double x=(bar.x+pastry.x-join)*.5;
    layout.match(rawBar,{x,line,0.},predictedBar.category==net::COFFEE_BAR_COUNTER && predictedBar.exists>0,-predictedBar.fy);
    layout.match(fit.raw,{x+join,line,0.},fit.last.category==net::PASTRY_DISPLAY && fit.last.exists>0,-fit.last.fy);
    layout.put("cafe_bar",x,line,barWidth,counterDepth,2.48,2*quarter);
    layout.put("cafe_pastry",x+join,line,displayWidth,counterDepth,1.51,2*quarter);
    constexpr double face=line-counterDepth*.5;
    layout.clear.push_back({x-barWidth*.5,face-1.60,x+join+displayWidth*.5,face});
    layout.clear.push_back({entryX-.96,frontY,entryX+.96,face});
    layout.reach.push_back({x,face-.68,0.});
    layout.reach.push_back({x+join,face-.68,0.});

    // The banquette faces +X. Two small tops share the two-seat bench;
    // across from it each bentwood chair has its own OBB and exit space.
    constexpr double benchX=-innerX+.37+.025;
    constexpr double clusterX=benchX+.835; // midpoint of banquette and its opposed chairs
    const auto booth=fit.take(net::CAFE_BOOTH_4X,{clusterX,-.31,clusterX,-.04});
    layout.put("cafe_booth",benchX,booth.y,2.48,.74,1.18,-quarter);
    for (double side : {-1.,1.}) {
        const auto tx=clusterX, ty=booth.y+side*.62;
        layout.put("cafe_round",tx,ty,roundSize,roundSize,.86);
        layout.put("cafe_chair",tx+tableSeat,ty,.49,.54,.87,quarter);
        layout.reach.push_back({tx+tableSeat+.75,ty,0.});
    }
    table(layout,fit.take(net::CAFE_TABLE_2X,{-2.91,-3.10,-2.67,-2.79}),true);
    table(layout,fit.take(net::CAFE_TABLE_2X,{1.76,-3.10,2.70,-2.79}),true);
    table(layout,fit.take(net::CAFE_TABLE_2X,{1.65,-.65,2.62,.36}),false);

    constexpr std::array<Rect,4> greens{{
        {-4.32,-3.36,-4.23,-2.96}, {4.08,-3.36,4.32,-2.74},
        {4.03,-.12,4.32,.69}, {-4.32,2.98,-3.94,3.38}
    }};
    for (const auto bounds : greens) {
        const auto p=fit.take(net::PLANTER,bounds);
        layout.put("cafe_planter",p.x,p.y,.54,.54,.93);
    }
}
} // namespace omg::shop
