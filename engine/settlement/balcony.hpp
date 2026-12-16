#pragma once

#include <algorithm>
#include <cmath>

namespace omg::city {
struct Building;
double balconyDepth(const Building &);

// Local metres along the wall, out from it, and up from the finished slab.
struct GuardMember {
  enum Kind { Post, Rail, Picket, Glass } kind;
  bool across;
  double left, right, back, front, base, top;
};

// The survey shell and both playable meshes share post centres and rail
// joints. The returns butt against the front cap without overlapping it.
inline void balconyGuard(double left, double right, double depth, auto &&emit,
                         bool glazed = false) {
  constexpr double post = .078, picket = .039, cap = .094;
  const double front = depth - .09;
  left += .09;
  right -= .09;
  auto run = [&](bool across, double line, double a, double b, int spans) {
    auto member = [&](GuardMember::Kind kind, double lo, double hi,
                      double width, double z, double top) {
      const double l = line - width / 2, r = line + width / 2;
      if (across)
        emit(GuardMember{kind, true, lo, hi, l, r, z, top});
      else
        emit(GuardMember{kind, false, l, r, lo, hi, z, top});
    };
    member(GuardMember::Rail, a - post / 2, b + post / 2, cap, 1.02, 1.095);
    const double pitch = (b - a) / spans;
    const int divisions = int(std::ceil(pitch / .154));
    for (int i = 0; i <= spans; ++i) {
      const double x = a + pitch * i;
      member(GuardMember::Post, x - post / 2, x + post / 2, post, 0., 1.02);
      if (i == spans)
        break;
      const double lo = x + post / 2, hi = x + pitch - post / 2;
      member(GuardMember::Rail, lo, hi, .060, .075, .139);
      if (glazed) {
        member(GuardMember::Glass, lo, hi, .016, .139, 1.02);
      } else {
        for (int j = 1; j < divisions; ++j) {
          const double pos = x + pitch * j / divisions;
          member(GuardMember::Picket, pos - picket / 2, pos + picket / 2,
                 picket, .139, 1.02);
        }
      }
    }
  };
  const int spans = std::max(2, int(std::ceil((right - left) / 1.35)));
  run(true, front, left, right, spans);
  for (double x : {left, right})
    run(false, x, post / 2, front - (cap + post) / 2, 1);
}
} // namespace omg::city
