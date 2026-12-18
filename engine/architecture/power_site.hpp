#pragma once
#include "engine/settlement/model.hpp"
namespace omg::architecture {
namespace powerSite {
using city::Point;
inline constexpr Point origin{-216, 21};
inline Point local(Point p) { return origin - p; }
inline bool contains(Point p) {
  auto q = local(p);
  return q.x >= -39 && q.x <= 39 && q.y >= 0 && q.y < 53;
}
inline bool clear(Point p) {
  auto q = local(p);
  double x = q.x, y = q.y;
  if (y < 11.9)
    return true;
  if (x > 2 && x < 18 && y < 22.8)
    return false;
  if (x > 1.8 && y > 25)
    return false;
  if (x >= 18 && y > 12)
    return false;
  if (x > 1.32 && y <= 25)
    return true;
  if (x < -24)
    return false;
  if (x > -4.19 && x < -.421 && y > 15.84 && y < 19.52)
    return false;
  if (y < 18.55)
    return true;
  if (y < 19.5)
    return x > -9.4 && x < -4.6;
  if (x < -22.45 || x > .44 || y > 46.5)
    return false;
  if (x < -10 && y > 22.2)
    return false;
  if (x > -4.55 && y > 24.6 && y < 31.55)
    return false;
  if (y > 33.57 && y < 34.42)
    return x > -7.5 && x < -4.5;
  return y < 39.28;
}
} // namespace powerSite
} // namespace omg::architecture
