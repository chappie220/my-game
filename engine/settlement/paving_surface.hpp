#pragma once
#include "engine/settlement/model.hpp"
#include "engine/settlement/road_design.hpp"
#include <algorithm>
#include <cmath>

namespace omg::city {
// Vertex.metalRough.y in mesh.frag. UV is station and transverse distance
// in metres. The first channel stores signed lane fraction, or curb rise.
enum class Paving : unsigned { asphalt = 11, stripe, kerb, slab, meadow, junction };
inline constexpr glm::vec3 whitePaint{.88f,.87f,.81f}, yellowPaint{1.f,.49f,.012f};
inline constexpr glm::vec3 slabTint{.44f,.41f,.34f};

// The facing, chamfer and top remain distinct along ramps to the crosswalk.
struct KerbSection { float across, rise; };
inline constexpr KerbSection kerbProfile[]{{0,0}, {.14f,.78f}, {.31f,1}, {1,1}};

// All widths are measured from the centreline, except the kerbstone itself.
// Heights are relative to the graded survey at the sampling station.
struct RoadSection {
    double half, lane, kerb, gutter, crown, rise;
    // Signed distance from the outside of the nearest mid-block stop.
    double stopDistance = std::numeric_limits<double>::infinity();
    static RoadSection surveyed(double half) {
        if (half == .5 * frontageWidth)
            return {half,frontageLane,.18,.09,.05,.09};
        return {half,half-std::min(half*.29,1.52),.09,.09,.05,.09};
    }
    double roadHeight(double distance) const {
        return gutter+crown*std::max(0.,1.-distance/lane);
    }
    double footwayHeight(double distance) const {
        const double across=(distance-lane)/kerb;
        for(size_t i=1;i<std::size(kerbProfile);++i) {
            const auto a=kerbProfile[i-1],b=kerbProfile[i];
            if(across<=b.across)
                return gutter+rise*std::lerp(a.rise,b.rise,(across-a.across)/(b.across-a.across));
        }
        return gutter+rise;
    }
};
// Station is measured along the trimmed polyline, including turns.
struct Crossings {
    static constexpr double start=.6, end=4.2, stop=end+stopGap, stopEnd=stop+stopThickness;
    static constexpr double minApproach=stopEnd+1.2;
    double length;
    bool first, last, marked;
    Crossings(Road kind,double span,double startCut,double endCut)
        : length(span), first(startCut>0), last(endCut>0),
          marked(kind!=Road::Path && kind!=Road::Highway && (first || last)
                 && span>=minApproach*(first+last)) {}
    double distance(double station) const {
        return std::min(first ? station : length,last ? length-station : length);
    }
    double ramp(double station) const {
        const double d=distance(station);
        return marked ? glm::smoothstep(0.,.6,std::max(start-d,d-end)) : 1.;
    }
};

inline double approachCut(const Graph &graph,unsigned node,double half) {
    auto hub=std::ranges::find(graph.intersections,node,&Intersection::node);
    if(hub==graph.intersections.end()) return 0.; // dead end
    return std::sqrt(hub->radius*hub->radius-half*half);
}

using SectionAt = std::function<RoadSection(const Edge &, std::size_t, Point)>;
// Exact profile changes on a surveyed segment, in survey coordinates.
struct ProfileCuts {
    Id edge;
    std::size_t segment;
    std::span<const Point> positions;
};
// The oriented outside edge has the pavement on its left. A frontage
// can continue the slab out to a doorway at a different finished grade.
struct ForecourtPoint { Point position; double lift; };
using ForecourtAt = std::function<std::optional<ForecourtPoint>(Point edge, Point direction)>;
Pavement paveWithProfile(Graph &, const Survey &, const std::function<bool(Point)> &emit,
                         const SectionAt &, std::optional<ProfileCuts> cuts = std::nullopt,
                         const ForecourtAt &forecourt = {});
} // namespace omg::city
