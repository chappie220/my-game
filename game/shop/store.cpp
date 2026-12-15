#include "game/shop/scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace omg::shop {
namespace {
namespace c = highrise::commercial;
constexpr double quarterTurn = std::numbers::pi / 2.;
constexpr double aisle = 1.12;
constexpr double shelfWidth = .74, shelfLength = 1.80;
constexpr double counterDepth = .76;

// The network predicts an unordered set. Match each fixture to a distinct
// proposal. A missing class may borrow a low-confidence slot, but an optional
// plant must be present in the sampled set. Use metres for the distance cost.
struct Match {
    std::span<const Proposal> predictions;
    std::array<bool,c::slots> used{};
    Proposal last{};

    Point take(int role, double x, double y) {
        auto index = predictions.size();
        double best = 1e30;
        for (std::size_t i=0; i<predictions.size(); ++i) {
            if (used[i]) continue;
            const auto &p = predictions[i];
            const double dx = p.x*halfWidth-x, dy = p.y*halfDepth-y;
            // A valid matching prediction beats every out-of-class option.
            const double cost = dx*dx+dy*dy + (role!=p.category ? 400. : 0.)
                                + (p.exists<=0 ? 160. : 0.) - .1*p.exists;
            if (cost<best) { best=cost; index=i; }
        }
        if (index==predictions.size()) return {x,y,0.};
        used[index]=true;
        const auto &p=predictions[index];
        last=p;
        return {halfWidth*p.x,halfDepth*p.y,0.};
    }
};

// Project the shelf centres onto the nearest ordered parallel runs with
// a shared pitch lower bound. Removing the pitch makes this a tiny isotonic
// least-squares problem. Pooling adjacent violations avoids a leftward bias
// when several noisy shelves land in almost the same place.
void alignShelves(std::span<double> xs, double leftWall, double rightWall) {
    std::ranges::sort(xs);
    constexpr double pitch=shelfWidth+aisle;
    const double lo=leftWall+aisle+shelfWidth*.5;
    const double hi=rightWall-aisle-shelfWidth*.5-pitch*double(xs.size()-1);
    if (lo>hi) throw std::logic_error("insufficient shop frontage for shelf pitch");
    struct Pool { double sum; int n; double mean() const { return sum/n; } };
    std::array<Pool,3> pools{};
    std::size_t end=0;
    for (std::size_t i=0; i<xs.size(); ++i) {
        pools[end++]={xs[i]-pitch*double(i),1};
        while (end>=2 && pools[end-2].mean()>pools[end-1].mean()) {
            pools[end-2].sum+=pools[end-1].sum;
            pools[end-2].n+=pools[end-1].n;
            --end;
        }
    }
    std::size_t i=0;
    for (std::size_t j=0; j<end; ++j)
        for (int k=0; k<pools[j].n; ++k,++i)
            xs[i]=std::clamp(pools[j].mean(),lo,hi)+pitch*double(i);
}
} // namespace

void furnishStore(Layout &out,std::span<const Proposal> proposals) {
    if (proposals.size()>c::slots) throw std::invalid_argument("too many store proposals");
    Match fit{proposals};
    auto active=[&](int id){
        return std::ranges::count_if(proposals,[&](const auto &p){
            return p.category==id && p.exists>0;
        });
    };

    // Share a service spine. Leave a real staff lane behind the till that
    // exits into the rear cross aisle before the stockroom door.
    const auto pos=fit.take(c::CHECKOUT_COUNTER,3.06,-2.16);
    const auto check=fit.last;
    const auto food=fit.take(c::HOT_FOOD_COUNTER,3.06,-.26);
    const double line=std::clamp(.5*(pos.x+food.x),3.00,innerX-aisle-counterDepth*.5);
    const double tillY=std::clamp(pos.y,-2.18,-2.04);
    const double hotY=std::clamp(food.y,-.33,-.17);
    const double front=line-counterDepth*.5, staff=line+counterDepth*.5;
    out.match(pos,{line,tillY,0},check.category==c::CHECKOUT_COUNTER && check.exists>0,-check.fx);
    out.match(food,{line,hotY,0},fit.last.category==c::HOT_FOOD_COUNTER && fit.last.exists>0,-fit.last.fx);
    out.put("store_checkout",line,tillY,1.70,counterDepth,1.43,quarterTurn);
    out.put("store_hot",line,hotY,1.48,counterDepth,1.61,quarterTurn);
    out.clear.push_back({.32,tillY-.56,front-.01,tillY+.56});
    out.reach.push_back({front-.49,tillY,0});
    out.reach.push_back({.52,tillY,0});
    out.reach.push_back({front-.49,hotY,0});
    out.clear.push_back({staff,-3.04,innerX,1.96});
    out.reach.push_back({(staff+innerX)*.5,tillY,0});

    // Back of the cooler tracks the uninterrupted solid wall, never the
    // door partition. Six separate display bays share one fixture envelope.
    const auto drink=fit.take(c::DRINK_COOLER_WALL,-1.2,3.30);
    const double coolerX=std::clamp(drink.x,-1.48,-.54);
    const double coolerY=rearY-.38-.035;
    out.match(drink,{coolerX,coolerY,0},fit.last.category==c::DRINK_COOLER_WALL && fit.last.exists>0,-fit.last.fy);
    out.put("store_cooler",coolerX,coolerY,4.65,.76,2.23,std::numbers::pi);
    out.reach.push_back({coolerX,coolerY-.92,0});
    if (active(c::PLANTER)) {
        const auto p=fit.take(c::PLANTER,-4.18,3.34);
        out.put("store_plant",std::clamp(p.x,-4.31,-4.13),
                std::clamp(p.y,3.12,3.41),.45,.45,1.04);
    }

    // Use the learned shelf count subject to the available clear width.
    // Four full-depth gondolas would pinch the cashier-side access lane.
    const int count=active(c::GONDOLA_SHELF)>=3 ? 3 : 2;
    std::array<double,3> centres{};
    struct Rack { Point raw; Proposal prediction; };
    std::array<Rack,3> original{};
    double meanY=0.;
    for (int i=0; i<count; ++i) {
        const auto rack=fit.take(c::GONDOLA_SHELF,count==3?-3.+i*2.05:-2.72+i*3.11,-.12);
        centres[i]=rack.x;
        original[i]={rack,fit.last};
        meanY+=rack.y;
    }
    auto shelves=std::span(centres).first(count);
    alignShelves(shelves,-innerX,front);
    if (out.scorer) {
        std::sort(original.begin(),original.begin()+count,[](const auto &a,const auto &b) {
            return a.raw.x < b.raw.x;
        });
    }
    const double y=std::clamp(meanY/count,-.17,-.11);
    // Both cross aisles traverse the full retail floor; the second links
    // the staff lane, stockroom and the public aisles without a dead end.
    out.clear.push_back({-innerX,-2.26,front,-1.13});
    out.clear.push_back({-innerX,.82,innerX,1.96});
    out.reach.push_back({backdoorX,1.42,0});
    double previous=-innerX;
    auto lane=[&](double next) {
        const auto x=(previous+next)*.5;
        out.clear.push_back({previous,-1.70,next,1.39});
        for (double v : {-1.70,y,1.39}) out.reach.push_back({x,v,0});
    };
    std::size_t rackIndex=0;
    for (double x:shelves) {
        const auto &a=original[rackIndex++];
        out.match(a.raw,{x,y,0},a.prediction.category==c::GONDOLA_SHELF && a.prediction.exists>0,
                  std::abs(a.prediction.fx));
        if (out.scorer)
            out.scorer->circulation += x-shelfWidth*.5-previous-aisle;
        lane(x-shelfWidth*.5);
        out.put("store_gondola",x,y,shelfLength,shelfWidth,1.44,quarterTurn);
        previous=x+shelfWidth*.5;
    }
    lane(front);
}
} // namespace omg::shop
