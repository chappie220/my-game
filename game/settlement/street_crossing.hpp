#pragma once
#include "engine/settlement/paving_surface.hpp"
#include "game/settlement/walkable_plan.hpp"

namespace omg::settlement::walkable {
// Include both ends of each solid approach and sample each ramp in quarters.
inline constexpr std::array crossingCuts{
    stopWest-city::solidLength-2., stopWest-city::solidLength, stopWest,
    crossingWest-.60, crossingWest-.45, crossingWest-.30, crossingWest-.15, crossingWest,
    crossingEast, crossingEast+.15, crossingEast+.30, crossingEast+.45, crossingEast+.60,
    stopEast, stopEast+city::solidLength, stopEast+city::solidLength+2.
};

inline city::RoadSection frontageSection(double x,double lane,double walk) {
    const auto distance=std::max(crossingWest-x,x-crossingEast);
    const auto ramp=glm::smoothstep(0.,.6,distance);
    return {lane+walk,lane,.18,.033,0.,.046*ramp,std::max(stopWest-x,x-stopEast)};
}

inline constexpr auto crossingPaint=[] {
    constexpr auto zebra=city::Zebra::fit(city::frontageLane);
    std::array<Rect,zebra.bars+2> marks{};
    for(int i=0;i<zebra.bars;++i) {
        const double y=i*zebra.pitch-zebra.extent();
        marks[i]={crossingWest,y,crossingEast,y+zebra.width};
    }
    constexpr double edge=city::frontageLane*city::stopEdge;
    marks[zebra.bars]={stopWest,-edge,crossingWest-stopGap,city::dividerHalf};
    marks[zebra.bars+1]={crossingEast+stopGap,-city::dividerHalf,stopEast,edge};
    return marks;
}();
}
