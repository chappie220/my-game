#include "engine/underground/occupancy.hpp"
#include <algorithm>
namespace omg::underground {
namespace {
double distance(V p, const Reservation &b) {
  if (!b.tube)
    return glm::distance(p, glm::clamp(p, b.bounds.lo, b.bounds.hi));
  auto [a, end, r] = *b.tube;
  auto v = end - a;
  return glm::distance(p,
                       a + v * std::clamp(dot(p - a, v) / dot(v, v), 0., 1.)) -
         r;
}
} // namespace
bool conflict(const Reservation &a, const Reservation &b) {
  double gap = std::max(a.clearance, b.clearance);
  if (glm::any(glm::greaterThan(a.bounds.lo, b.bounds.hi + gap)) ||
      glm::any(glm::greaterThan(b.bounds.lo, a.bounds.hi + gap)))
    return false;
  for (auto p : a.ports)
    for (auto q : b.ports)
      if (p.permits == b.purpose && q.permits == a.purpose &&
          p.point == q.point &&
          glm::all(glm::lessThanEqual(p.point, a.bounds.hi)) &&
          glm::all(glm::greaterThanEqual(p.point, a.bounds.lo)) &&
          glm::all(glm::greaterThanEqual(p.point, b.bounds.lo)) &&
          glm::all(glm::lessThanEqual(p.point, b.bounds.hi)) &&
          glm::any(glm::equal(glm::max(a.bounds.lo, b.bounds.lo),
                              glm::min(a.bounds.hi, b.bounds.hi))))
        return false;
  if (!a.tube && !b.tube) {
    V d = glm::max(a.bounds.lo - b.bounds.hi, b.bounds.lo - a.bounds.hi);
    return glm::all(glm::lessThan(d, V(0))) || length(glm::max(d, V(0))) < gap;
  }
  if (!a.tube)
    return conflict(b, a);
  auto [u, v, r] = *a.tube;
  // Distance to a convex body along a line is convex.
  auto f = [&](double t) { return distance(glm::mix(u, v, t), b); };
  double l = 0, h = 1;
  for (int i = 0; i < 90; i++) {
    double m = (2 * l + h) / 3, n = (l + 2 * h) / 3;
    if (f(m) < f(n))
      h = n;
    else
      l = m;
  }
  return f((l + h) * .5) < r + gap;
}
std::expected<Reservation, Unbuilt> Index::reserve(Reservation r,
                                                   std::span<const V> options) {
  for (auto &e : entries)
    if (e.id == r.id || e.priority < r.priority)
      throw std::logic_error("duplicate or unsorted reservation");
  auto tryAt = [&](V delta) {
    auto candidate = r;
    candidate.bounds.lo += delta;
    candidate.bounds.hi += delta;
    for (auto &p : candidate.ports)
      p.point += delta;
    if (candidate.tube) {
      candidate.tube->a += delta;
      candidate.tube->b += delta;
    }
    if (std::ranges::any_of(entries,
                            [&](auto &e) { return conflict(e, candidate); }))
      return false;
    entries.push_back(candidate);
    return true;
  };
  if (tryAt({}))
    return entries.back();
  for (auto offset : options)
    if (tryAt(offset))
      return entries.back();
  return std::unexpected(Unbuilt::Occupied);
}
} // namespace omg::underground
