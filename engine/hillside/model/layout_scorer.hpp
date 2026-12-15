#pragma once

#include <algorithm>
#include <cmath>

namespace omg::dit {
// Bounded accumulator shared by the commercial projection paths. Position is
// in metres. A missing required label incurs a cost even if its substitute
// happens to lie in the right bay. Rewards never override hard room guards.
struct LayoutScorer {
    double displacement{}, axis_fit{}, clearance{}, circulation{};
    unsigned matches{}, substituted{};
    void placement(double dx, double dy, bool matched, double alignment = 0.) noexcept {
        displacement += std::sqrt(dx*dx+dy*dy);
        axis_fit += std::clamp(alignment, 0., 1.);
        ++matches;
        substituted += !matched;
    }
    [[nodiscard]] double score() const noexcept {
        return 100. - 5.*displacement - 6.*substituted + 1.5*axis_fit + 4.*clearance + 3.*circulation;
    }
};
}
