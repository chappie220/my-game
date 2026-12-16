#include "game/settlement/walkable_plan.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace omg::settlement::walkable {
namespace {
using U64=std::uint64_t;
U64 parcelSeed(U64 seed,U64 id) {
    // Counter-derived parcel streams are independent of enumeration order.
    U64 v=seed+0x9e3779b97f4a7c15ULL*(id+1);
    v=(v^(v>>30))*0xbf58476d1ce4e5b9ULL;
    v=(v^(v>>27))*0x94d049bb133111ebULL;
    return v^(v>>31);
}
enum class District { Arterial, Local, Slope, NeighborhoodMixed };
struct Lot { U64 id; double x, side; District district; unsigned rank; };
constexpr std::array lots{
    Lot{101,-20.,1.,District::Arterial,0}, Lot{102,17.,1.,District::Arterial,1},
    Lot{201,-26.,-1.,District::Local,0}, Lot{202,-13.,-1.,District::Local,1},
    Lot{301,7.,-1.,District::Slope,0}, Lot{302,26.,-1.,District::Slope,1},
    Lot{401,56.,-1.,District::NeighborhoodMixed,0}
};
constexpr std::array<std::string_view,3> styles{"coastal_villa","urban_modern","rural_cabin"};
}
Rect forecourt(const Plan &district,const Parcel &lot) {
    const auto &road=lot.approach.x<district.roads.front().b.x ? district.roads.front() : district.roads.back();
    const double half=lot.kind==Kind::HillsideHouse ? 1.32 : (lot.footprint.x1-lot.footprint.x0)*.5;
    const double outer=road.halfWidth+road.sidewalkWidth;
    const double y=lot.approach.y>0 ? outer : -outer-2.1;
    return {lot.origin.x-half,y,lot.origin.x+half,y+2.1};
}
Plan plan(U64 seed) {
    Plan result;
    result.roads.push_back({{-43.,0.,0.},{40.,0.,0.},city::frontageLane,city::frontageWalk});
    result.roads.push_back({{40.,0.,0.},{74.,0.,0.},city::frontageLane,city::frontageWalk});
    result.spawn={-24.,-result.roads.front().halfWidth-1.25,0.};
    // Stratify paired districts to keep the complete showcase available at
    // every seed. The seed chooses which member receives each program.
    const unsigned arterial = unsigned(parcelSeed(seed,100)&1u);
    const unsigned local = unsigned(parcelSeed(seed,200)&1u);
    const auto region = parcelSeed(seed,300)%styles.size();
    for(auto lot:lots) {
        Parcel p;
        p.id=lot.id;
        p.seed=parcelSeed(seed,lot.id);
        double w{},d{},front{};
        switch(lot.district) {
        case District::Arterial:
            p.kind=lot.rank==arterial?Kind::MixedUse:Kind::HighRise;
            p.floors=p.kind==Kind::MixedUse?5:4+int(p.seed%2);
            w=16.; d=12.3; front=11.;
            break;
        case District::Local:
            p.kind=lot.rank==local?Kind::Cafe:Kind::Store;
            p.floors=1;
            w=5.; d=4.2; front=3.9;
            break;
        case District::Slope:
            p.kind=Kind::HillsideHouse;
            p.floors=2;
            p.style=styles[(region+lot.rank)%styles.size()];
            w=6.4; d=6.6; front=4.75;
            break;
        case District::NeighborhoodMixed:
            p.kind=Kind::MixedUse;
            p.floors=3+int(p.seed%2);
            w=16.; d=12.3; front=11.;
            break;
        }
        // Closest point on the generated arterial, and the lot-facing
        // normal. The outward facade vector is always opposite that normal.
        auto distance = [&](const Road &r) {
            return std::abs(lot.x-std::clamp(lot.x,r.a.x,r.b.x));
        };
        const auto &road=*std::ranges::min_element(result.roads,{},distance);
        const double curb=road.halfWidth+road.sidewalkWidth;
        const auto sx=std::clamp(lot.x,road.a.x,road.b.x);
        const double facadeSetback=curb+2.1;
        p.origin={sx,lot.side*(facadeSetback+front),lot.district==District::Slope?.64:0.};
        p.approach={sx,lot.side*(road.halfWidth+road.sidewalkWidth*.5),0.};
        p.yaw=lot.side>0.?0.:std::numbers::pi_v<double>;
        p.footprint={p.origin.x-w,p.origin.y-d,p.origin.x+w,p.origin.y+d};
        result.parcels.push_back(p);
    }
    return result;
}
} // namespace omg::settlement::walkable
