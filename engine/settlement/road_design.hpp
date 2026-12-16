#pragma once

#include <algorithm>

namespace omg::city {
// Half-section of a shopping street with kerbside parking, in metres.
inline constexpr double frontageWidth = 13.9, frontageLane = 4.3;
inline constexpr double frontageWalk = .5 * frontageWidth - frontageLane;
// The stop covers the full width of both adjoining paint strokes.
// The centre and half-width of the edge stripe also appear in mesh.frag.
inline constexpr double stopEdge = .91 + .017, dividerHalf = .075;
inline constexpr double stopGap = 1.6, stopThickness = .35, solidLength = 12.;

struct Zebra {
    int bars;
    double pitch, width;
    constexpr double extent() const { return .5 * ((bars - 1) * pitch + width); }
    // Fit the two outer edges symmetrically around the crown.
    static constexpr Zebra fit(double lane) {
        const double span = 2. * (lane - .4);
        const int count = std::clamp(int((span + .5) / .9 + .5), 4, 9);
        const double width = std::clamp(.4 + (span + .5 - count * .9) / (2 * count - 1), .38, .42);
        return {count, (span - width) / (count - 1), width};
    }
};
}
