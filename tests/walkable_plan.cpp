#include "game/settlement/walkable_plan.hpp"

#include <array>
#include <cmath>
#include <stdexcept>
#include <iostream>

namespace {
void check(bool b,const char *reason) { if(!b) throw std::runtime_error(reason); }
using namespace omg::settlement::walkable;
void test(std::uint64_t seed) {
    const auto p=plan(seed), r=plan(seed);
    check(p.roads.size()==2 && p.parcels.size()==7,"layout lost a program slot");
    check(p.roads[0].b.x==p.roads[1].a.x && p.roads[0].b.y==p.roads[1].a.y,
          "road segments do not join");
    std::array<unsigned,5> kinds{};
    for(std::size_t i=0;i<p.parcels.size();++i) {
        const auto &a=p.parcels[i], &b=r.parcels[i];
        const auto &road=p.roads[a.origin.x>p.roads.front().b.x?1u:0u];
        const double curb=road.halfWidth+road.sidewalkWidth;
        ++kinds[static_cast<unsigned>(a.kind)];
        check(a.id==b.id && a.seed==b.seed && a.kind==b.kind && a.floors==b.floors &&
              a.style==b.style && a.yaw==b.yaw && a.origin.y==b.origin.y,"seed replay diverged");
        const double dot=std::cos(a.yaw)*std::copysign(1.,a.origin.y);
        check(std::abs(dot-1.)<1e-12,"facade points away from road");
        check(a.approach.x==a.origin.x && std::abs(a.approach.y)>=road.halfWidth &&
              std::abs(a.approach.y)<=curb,"approach off sidewalk");
        const auto &f=a.footprint;
        check(f.y0>curb || f.y1<-curb,"building overhang crosses sidewalk");
        check(f.x0>=road.a.x && f.x1<road.b.x,"parcel driveway outside road span");
        for(std::size_t j=0;j<i;++j) {
            const auto &g=p.parcels[j].footprint;
            check(f.x1<g.x0 || g.x1<f.x0 || f.y1<g.y0 || g.y1<f.y0,"overlapping parcels");
        }
    }
    check(p.parcels.back().kind==Kind::MixedUse && p.parcels.back().floors>=3 &&
          p.parcels.back().floors<=4 && p.parcels.back().origin.x>p.roads[1].a.x,
          "missing neighborhood mixed-use program");
    check(kinds==std::array<unsigned,5>{2,1,1,1,2},"seed omitted a building program");
}
}
int main() try {
    for(std::uint64_t seed=0;seed<256;++seed) test(seed);
    std::cout<<"walkable planning: 256 deterministic seeds, facade/sidewalk alignment, no overlaps\n";
} catch(const std::exception &e) { std::cerr<<e.what()<<'\n'; return 1; }
