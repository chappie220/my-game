#include "engine/physics/interior_motion.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace omg::city::home {
namespace {
// Geometry is in building-local metres. The smaller tolerance is used for
// contact; the larger one samples the open interval after a support edge.
constexpr double tolerance = 1.e-9, edgeProbe = 1.e-7;
constexpr double noGround = -std::numeric_limits<double>::infinity();

bool fraction(double value) { return value >= 0. && value <= 1.; }

bool overlaps(Vec feet, const Box &box, double clearance = 0.) {
  return box.hi.z > feet.z + clearance + tolerance &&
         box.lo.z < feet.z + bodyHeight - tolerance;
}

bool inside(Point p, const Box &box) {
  // An exact tread edge can move a few ulps through the rotated survey
  // frame. Include it on both sides and resolve to the higher support.
  return p.x >= box.lo.x - tolerance && p.x <= box.hi.x + tolerance &&
         p.y >= box.lo.y - tolerance && p.y <= box.hi.y + tolerance;
}

bool intersects(Point p, const Box &box) {
  auto d = p - glm::clamp(p, Point(box.lo), Point(box.hi));
  return glm::dot(d, d) < (bodyRadius - tolerance) * (bodyRadius - tolerance);
}

struct Rotation {
  double c{1.}, s{};
  Rotation() = default;
  explicit Rotation(double angle) : c(std::cos(angle)), s(std::sin(angle)) {}
  Point inverse(Point v) const {
    return {c * v.x + s * v.y, c * v.y - s * v.x};
  }
  Point forward(Point v) const {
    return {c * v.x - s * v.y, c * v.y + s * v.x};
  }
};

// The foot centre chooses one reachable layer. In particular the survey
// under a building cannot silently fill a hole in an upper slab.
double support(const Collision &c, Point p, double z) {
  double height = noGround;
  bool covered = false;
  for (const auto &box : c.plan.surfaces) {
    if (!inside(p, box))
      continue;
    covered = true;
    if (box.hi.z <= z + stepHeight + tolerance)
      height = std::max(height, box.hi.z);
  }
  if (!covered && c.outside) {
    if (!c.plan.levels.empty()) {
      auto base = c.plan.levels.front().inside;
      base.lo -= c.plan.thickness;
      base.hi += c.plan.thickness;
      if (inside(p, base))
        return noGround;
    }
    height = c.outside(p);
  }
  return std::abs(height - z) <= stepHeight + tolerance ? height : noGround;
}

// Sills and furniture are never climbable. Walkable solids have shin
// clearance so the foot centre can advance onto a tread before rising.
template <typename Test>
bool anyBlocker(const Collision &c, Vec feet, Test test) {
  for (auto &box : c.plan.barriers)
    if (overlaps(feet, box) && test(box))
      return true;
  for (auto &box : c.furniture)
    if (overlaps(feet, box) && test(box))
      return true;
  for (auto &box : c.plan.surfaces)
    if (overlaps(feet, box, c.shinClearance) && test(box))
      return true;
  return false;
}

// In the inverse pin frame, the upright player is still a disc. Keep
// handles separate so the whole slab is not inflated to the lever depth.
template <typename Test> bool anyOriented(const Collision &c, Vec feet, Test test) {
  for (const auto &body : c.oriented) {
    if (!overlaps(feet, body.local))
      continue;
    Rotation rotation(body.yaw);
    Point p = rotation.inverse(Point(feet) - body.origin);
    if (test(body.local, p, rotation))
      return true;
  }
  for (size_t i = 0; i < c.doors.size(); ++i) {
    const auto &d = c.plan.doors[i];
    if (!overlaps(feet, d.closed))
      continue;
    Rotation rotation(d.angle(c.doors[i]));
    Point p = d.hinge + rotation.inverse(Point(feet) - d.hinge);
    for (const auto &box : d.bodies())
      if (overlaps(feet, box) && test(box, p, rotation))
        return true;
  }
  return false;
}

bool blocked(const Collision &c, Vec feet) {
  return anyBlocker(
             c, feet,
             [feet](const Box &box) { return intersects(Point(feet), box); }) ||
         anyOriented(c, feet, [](const Box &box, Point p, Rotation) {
           return intersects(p, box);
         });
}

struct Hit {
  double distance;
  Point normal{};

  void record(double t, Point n) {
    if (t >= -tolerance && t <= distance &&
        (t < distance || normal == Point{} || n.x < normal.x ||
         (n.x == normal.x && n.y < normal.y))) {
      distance = std::max(0., t);
      normal = n;
    }
  }
};

// Cast a disc against a box, i.e. a point against its rounded Minkowski
// sum. Faces alone would turn a rounded jamb into a square snagging corner.
// Direction is unit length and all contact distances are in metres.
void cast(Hit &hit, Point p, Point direction, const Box &box,
          Rotation rotation = {}) {
  Point a(box.lo), b(box.hi), end = p + direction * hit.distance;
  if (glm::any(glm::lessThan(glm::max(p, end), a - bodyRadius)) ||
      glm::any(glm::greaterThan(glm::min(p, end), b + bodyRadius)))
    return;

  for (int i : {0, 1}) {
    // Projecting a tangent along an oblique leaf can leave a few ulps.
    if (std::abs(direction[i]) <= 8. * std::numeric_limits<double>::epsilon())
      continue;
    Point n{};
    n[i] = direction[i] > 0. ? -1. : 1.;
    double face = direction[i] > 0. ? a[i] : b[i];
    double t = (face + bodyRadius * n[i] - p[i]) / direction[i];
    double other = p[1 - i] + direction[1 - i] * t;
    if (other >= a[1 - i] && other <= b[1 - i])
      hit.record(t, rotation.forward(n));
  }
  for (double x : {a.x, b.x})
    for (double y : {a.y, b.y}) {
      Point d = p - Point{x, y};
      double along = -glm::dot(direction, d);
      double cross = d.x * direction.y - d.y * direction.x;
      double h2 = bodyRadius * bodyRadius - cross * cross;
      // Grazing a rounded corner matches the tolerance of intersects().
      if (along <= 0. || h2 <= 2. * bodyRadius * tolerance)
        continue;
      double t = along - std::sqrt(h2);
      if (t >= -tolerance && t <= hit.distance)
        hit.record(t, rotation.forward(glm::normalize(d + direction * t)));
    }
}

// A fixed player's path in the rotating frame is a circular arc. Minimise
// distance to the closed rectangle over that arc, including its endpoints.
// A face minimum lies at a coordinate extremum or a face crossing. A corner
// minimum lies on its radial ray. These finite candidates cover arbitrarily
// short contacts without time sampling. The inverse arc runs CCW by contract.
bool sweepsArc(const Box &box, Point start, Point end, double radius) {
  if (intersects(start, box) || intersects(end, box))
    return true;
  if (start == end || radius == 0.)
    return false;
  auto contact = [&](Point q) {
    return start.x * q.y >= start.y * q.x && q.x * end.y >= q.y * end.x &&
           intersects(q, box);
  };
  for (int i : {0, 1}) {
    for (double x : {-radius, radius}) {
      Point q{};
      q[i] = x;
      if (contact(q))
        return true;
    }
    for (double x : {box.lo[i], box.hi[i]}) {
      if (std::abs(x) > radius)
        continue;
      double y = std::sqrt(radius * radius - x * x);
      for (double sign : {-1., 1.}) {
        Point q{};
        q[i] = x;
        q[1 - i] = sign * y;
        if (contact(q))
          return true;
      }
    }
  }
  for (double x : {box.lo.x, box.hi.x})
    for (double y : {box.lo.y, box.hi.y}) {
      Point corner{x, y};
      if (corner != Point{} && contact(glm::normalize(corner) * radius))
        return true;
    }
  return false;
}

// Even a large displacement must visit each riser. Split at XY entry/exit
// events, not at a fixed fraction of the tread width, to preserve narrow gaps.
Hit nextEdge(const Plan &plan, Vec feet, Point direction, double limit) {
  Hit edge{limit};
  for (auto &box : plan.surfaces) {
    if (std::abs(feet.z - box.hi.z) > stepHeight + tolerance)
      continue;
    for (int i : {0, 1}) {
      if (direction[i] == 0.)
        continue;
      for (double side : {box.lo[i] - tolerance, box.hi[i] + tolerance}) {
        double t = (side - feet[i]) / direction[i];
        // A numerically parallel motion can land exactly on a seam.
        // Do not spend the whole iteration budget revisiting that edge.
        if (t < 0. || t > edge.distance ||
            (t == 0. && side + direction[i] * edgeProbe == side))
          continue;
        double other = feet[1 - i] + direction[1 - i] * t;
        if (other >= box.lo[1 - i] - tolerance &&
            other <= box.hi[1 - i] + tolerance) {
          Point n{};
          n[i] = direction[i] > 0. ? -1. : 1.;
          edge.record(t, n);
        }
      }
    }
  }
  return edge;
}
} // namespace

bool doorClear(const Door &door, double current, double next, Vec feet) {
  if (!fraction(current) || !fraction(next) ||
      !std::isfinite(glm::length(feet)) ||
      !std::isfinite(glm::length(door.hinge)) ||
      !(std::abs(door.sweep) <= std::numbers::pi / 2.))
    return false;
  if (!overlaps(feet, door.closed))
    return true;
  auto offset = Point(feet) - door.hinge;
  double a = door.angle(current), b = door.angle(next);
  auto start = Rotation(std::max(a, b)).inverse(offset);
  auto end = Rotation(std::min(a, b)).inverse(offset);
  for (const auto &box : door.bodies())
    if (overlaps(feet, box) && sweepsArc(box.translated(-Vec(door.hinge, 0.)),
                                         start, end, glm::length(offset)))
      return false;
  return true;
}

bool canStand(const Collision &c, Vec feet) {
  return c.doors.size() == c.plan.doors.size() &&
         std::ranges::all_of(c.doors, fraction) &&
         std::isfinite(glm::length(feet)) &&
         std::abs(support(c, Point(feet), feet.z) - feet.z) <= tolerance &&
         !blocked(c, feet);
}

Vec walk(const Collision &c, Vec feet, Point displacement) {
  if (!canStand(c, feet) || !std::isfinite(glm::length(displacement)))
    return feet;
  // Each pass consumes an interval of travel or removes a blocking normal.
  // Bound work for malformed displacements and wedged opposing contacts.
  unsigned contacts = 0;
  for (unsigned pass = 0; pass < 4096 && contacts < 6; ++pass) {
    double length = glm::length(displacement);
    if (length <= tolerance)
      break;
    Point p(feet), direction = displacement / length;
    // A continuous terrain callback has no explicit edges. Bound its sample
    // spacing outside while crossing flat indoor surfaces analytically.
    double limit = length;
    if (c.outside &&
        (c.plan.levels.empty() || !inside(p, c.plan.levels.front().inside)))
      limit = std::min(limit, .10);
    auto edge = nextEdge(c.plan, feet, direction, limit);
    Hit hit{std::min(limit, edge.distance + edgeProbe)};
    anyBlocker(c, feet, [&](const Box &box) {
      cast(hit, p, direction, box);
      return false;
    });
    anyOriented(c, feet, [&](const Box &box, Point local, Rotation rotation) {
      cast(hit, local, rotation.inverse(direction), box, rotation);
      return false;
    });

    auto destination = [&](double distance) {
      Point target = p + distance * direction;
      return Vec(target, support(c, target, feet.z));
    };
    auto next = destination(hit.distance);
    if (next.z == noGround || blocked(c, next)) {
      // Stay on the last supported side of a drop or a low lintel.
      if (edge.normal == Point{} || edge.distance > hit.distance)
        break;
      hit = {std::max(0., edge.distance - edgeProbe), edge.normal};
      next = destination(hit.distance);
      if (next.z == noGround || blocked(c, next))
        break;
    }
    feet = next;
    displacement -= direction * hit.distance;
    if (hit.normal != Point{}) {
      displacement -= hit.normal * glm::dot(displacement, hit.normal);
      ++contacts;
    }
  }
  return feet;
}
} // namespace omg::city::home
