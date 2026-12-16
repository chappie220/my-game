#pragma once

#include "game/settlement/planet_anchor.hpp"
#include <optional>
#include <array>

namespace omg::city { struct Snapshot; }

namespace omg::settlement::walkable {
inline constexpr double replayEnd=115.,cruiseAhead=8.;

// Survey frame: the playable street's x axis follows the chosen surveyed
// centerline. Local y is the left normal; z is relative to the road datum.

struct XiangzhouSite {
    Plan district;
    std::uint64_t surveyRoad{}, surveyLayout{};
    std::size_t surveySegment{}; // index of the second endpoint in the selected polyline
    Point surveyOrigin{}, surveyEast{1,0,0};
    static constexpr int nx=65, ny=57;
    static constexpr double minX=-152., minY=-140., step=5.;
    std::array<double,nx*ny> heights{};
    std::array<float,nx*ny> water{};
    Point surveyPoint(Point local) const noexcept;
    double coastHeight(double x,double y) const noexcept;
    static double grade(double x,double y,double localHeight) noexcept;
    double outsideHeight(double x,double y) const noexcept;
    float surveyedWater(double x,double y) const noexcept;
};
PlanetAnchor makeAnchor(const planet::Definition&,const city::Snapshot&,const XiangzhouSite&);
std::optional<XiangzhouSite> trySelectPlayableSite(const city::Snapshot&,std::uint64_t seed);
XiangzhouSite selectXiangzhouSite(const city::Snapshot&,std::uint64_t seed);
XiangzhouSite xiangzhouSite(std::uint64_t seed);
}
