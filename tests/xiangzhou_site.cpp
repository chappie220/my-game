#include "game/settlement/xiangzhou_site.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

int main() {
    using namespace omg::settlement::walkable;
    const auto a=xiangzhouSite(4);
    const auto b=xiangzhouSite(4);
    if(a.surveyRoad!=b.surveyRoad || a.heights!=b.heights || a.water!=b.water ||
       a.district.parcels.size()!=7) return 1;
    const auto p=a.surveyPoint({10,0,1});
    if(std::abs(std::hypot(p.x-a.surveyOrigin.x,p.y-a.surveyOrigin.y)-10.)>1e-8 ||
       std::abs(p.z-a.surveyOrigin.z-1.)>1e-8) return 2;
    std::array<bool,5> kinds{};
    for(auto lot:a.district.parcels) kinds[static_cast<unsigned>(lot.kind)]=true;
    if(!std::ranges::all_of(kinds,[](bool v){return v;}) ||
       !std::ranges::all_of(a.heights,[](double v){return std::isfinite(v);})) return 3;
    const auto [low,high]=std::ranges::minmax(a.heights);
    if(high-low<.1 || a.outsideHeight(a.district.spawn.x,a.district.spawn.y)!=-.09 ||
       a.outsideHeight(-110.,30.)!=a.coastHeight(-110.,30.)) return 4;
    std::cout<<"road="<<a.surveyRoad<<" survey="<<a.surveyLayout
             <<" datum="<<a.surveyOrigin.z<<" min="<<low<<" max="<<high<<" maxWater="<<*std::ranges::max_element(a.water)<<'\n';
}
