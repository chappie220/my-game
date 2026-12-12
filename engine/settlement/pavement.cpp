#include "engine/settlement/roads.hpp"
#include <algorithm>
#include <array>
#include <numbers>
#include <tuple>

namespace omg::city {
namespace {
using Color = glm::vec3;
constexpr Color asphalt{.083, .093, .105}, sidewalk{.44, .41, .34},
    shoulder{.15, .16, .17}, curb{.62, .59, .54}, paint{.93, .91, .79};
constexpr double tau = 2 * std::numbers::pi;
Point left(Point p) { return {-p.y, p.x}; }
Point unit(double angle) { return {std::cos(angle), std::sin(angle)}; }
struct Sample {
  Point p;
  double lift;
};
struct Builder {
  const Survey &survey;
  Pavement meshes;
  bool enabled{true};
  glm::vec3 world(Sample a) const {
    return glm::vec3(a.p, survey(a.p).height + a.lift);
  }
  void triangle(Mesh &m, Sample a, Sample b, Sample c, Color tint) {
    if (!enabled)
      return;
    auto p = world(a), q = world(b), r = world(c);
    auto n = glm::cross(q - p, r - p);
    if (!(n.z > 0))
      throw std::domain_error("inverted pavement triangle");
    n = glm::normalize(n);
    auto t = glm::vec4(glm::normalize(q - p), 1);
    for (auto v : {p, q, r}) {
      m.indices.push_back(unsigned(m.vertices.size()));
      m.vertices.push_back({v, n, tint, {0, .87}, {}, t});
    }
  }
  void quad(Mesh &m, Sample a, Sample b, Sample c, Sample d, Color tint,
            bool flip = false) {
    if (flip) {
      triangle(m, a, b, d, tint);
      triangle(m, b, c, d, tint);
    } else {
      triangle(m, a, b, c, tint);
      triangle(m, a, c, d, tint);
    }
  }
};
constexpr int mid = 6;
using Row = std::array<Sample, 2 * mid + 1>;
// Shared station profile from right pavement to left pavement. The normal
// includes the miter scale when interpolating around an internal bend.
Row profile(Point p, Point normal, double half, double ramp = 1) {
  Row row;
  double walk = std::min(half * .29, 1.52);
  double lane = half - walk;
  std::array<double, 7> offsets{0,    .075,       .47 * lane, .86 * lane,
                                lane, lane + .09, half};
  for (int i = -mid; i <= mid; ++i) {
    double x = offsets[std::abs(i)];
    double lift = .09 + .05 * std::max(0., 1. - x / lane);
    if (std::abs(i) >= 5)
      lift = .09 + .09 * ramp;
    row[i + mid] = {p + (i < 0 ? -x : x) * normal, lift};
  }
  return row;
}
Color band(int distance) {
  return distance == 5 ? sidewalk : distance == 4 ? curb : shoulder;
}
struct Arm {
  unsigned edge;
  bool reverse;
  double angle, half, cut;
};
double gap(const Arm &a, const Arm &b) {
  double d = b.angle - a.angle;
  return d > 0 ? d : d + tau;
}
Junction classify(const Graph &g, const std::vector<Arm> &arms) {
  unsigned main = 0, collector = 0;
  for (auto &arm : arms) {
    auto road = g.edges[arm.edge].road;
    if (road == Road::Path)
      return Junction::Crossing;
    main += road == Road::Arterial;
    collector += road == Road::Collector;
  }
  if (arms.size() == 2)
    return Junction::Merge;
  if (arms.size() == 3)
    return Junction::Tee;
  if (arms.size() > 4)
    return Junction::Multi;
  return main == 2 && collector == 2 ? Junction::Roundabout : Junction::Cross;
}
// The disc contains the shared curb, turning arcs and conflicting movements.
// Circumscribe rather than inscribe it, so a tangent lot can never cut a curb.
Polygon reservation(Point center, double radius) {
  Polygon points;
  constexpr unsigned sides = 16;
  points.reserve(sides + 8);
  for (unsigned k = 0; k < sides; ++k)
    points.push_back(center + unit(k * tau / sides) *
                                  (radius / std::cos(tau / (2 * sides))));
  return points;
}
void reserveArm(Polygon &points, const Edge &edge, bool reverse,
                double radius) {
  if (edge.line.size() < 2 || !(radius >= edge.width * .5))
    throw std::invalid_argument("invalid reservation arm");
  auto p = reverse ? edge.line.back() : edge.line.front();
  auto q = reverse ? edge.line.at(edge.line.size() - 2) : edge.line.at(1);
  if (!(glm::length(q - p) > 0))
    throw std::invalid_argument("degenerate reservation arm");
  auto d = glm::normalize(q - p);
  double half = edge.width * .5;
  double cut = std::sqrt(radius * radius - half * half);
  // The full red line extends past the dropped curb and crossing (0..4 m).
  // A class-dependent sight leg continues on both sidewalk edges. Convex
  // closure joins the outer legs of adjacent arms into clear sight triangles.
  constexpr std::array sight{8., 7., 6., 5., 3.5, 2.};
  auto end = p + d * (cut + 4. + sight.at(unsigned(edge.road)));
  points.push_back(end - left(d) * half);
  points.push_back(end + left(d) * half);
}
Polygon hull(Polygon &points) {
  std::ranges::sort(points, {}, [](Point p) { return std::pair{p.x, p.y}; });
  Polygon out;
  out.reserve(points.size() + 1);
  for (int pass = 0; pass < 2; ++pass) {
    auto start = out.size();
    for (auto p : points) {
      while (out.size() >= start + 2) {
        auto b = out.back(), a = out[out.size() - 2];
        if (glm::dot(left(b - a), p - b) > 1e-8)
          break;
        out.pop_back();
      }
      out.push_back(p);
    }
    out.pop_back();
    std::ranges::reverse(points);
  }
  return out;
}
// Clip every incoming right-of-way to a chord of the same circle. Between
// consecutive chords, the curb follows the two flanking road widths.
// This also handles the long (>180 degree) gap on the outside of a bend.
Intersection junction(const Graph &g, unsigned node, std::vector<Arm> &arms,
                      Builder &out) {
  auto center = g.nodes[node].p;
  auto kind = classify(g, arms);
  Intersection j{derive(g.nodes[node].id, 103), node, kind, {}};
  std::sort(arms.begin(), arms.end(),
            [](auto &a, auto &b) { return a.angle < b.angle; });
  auto next = [&](unsigned i) -> Arm & { return arms[(i + 1) % arms.size()]; };
  double radius = kind == Junction::Roundabout ? 10.5 : 4.;
  for (unsigned i = 0; i < arms.size(); ++i) {
    auto &a = arms[i], &b = next(i);
    double angle = gap(a, b);
    if (angle < .25)
      throw std::domain_error("acute road junction");
    radius = std::max(radius, std::max(a.half, b.half) /
                                      std::sin(.5 * std::min(angle, tau * .5)) +
                                  1.6);
  }
  j.radius = radius;
  auto points = reservation(center, radius);
  for (const auto &a : arms)
    reserveArm(points, g.edges[a.edge], a.reverse, radius);
  j.exclusion = hull(points);
  auto cap = [&](Arm &a) {
    a.cut = std::sqrt(radius * radius - a.half * a.half);
    auto d = unit(a.angle);
    return profile(center + a.cut * d, left(d), a.half);
  };
  std::vector<Sample> perimeter;
  for (unsigned i = 0; i < arms.size(); ++i) {
    auto &a = arms[i], &b = next(i);
    auto r = cap(a), s = cap(b);
    j.boundary.push_back(r.front().p);
    j.boundary.push_back(r.back().p);
    for (int k = mid - 4; k <= mid + 4; ++k)
      perimeter.push_back(r[k]);
    double start = a.angle + std::asin(a.half / radius);
    double width =
        gap(a, b) - std::asin(a.half / radius) - std::asin(b.half / radius);
    int steps = std::max(2, int(std::ceil(radius * width / 1.25)));
    Sample inner = r[mid + 4], bevel = r[mid + 5], outer = r[mid + 6];
    for (int k = 1; k <= steps; ++k) {
      auto d = unit(start + width * k / steps);
      bool end = k == steps;
      // Bend ordinary corners inward toward the union of the two street
      // strips. Keep a round perimeter only on traffic circles and the
      // outside of sharp bends. The conservative reservation is unchanged.
      double outerRadius = radius;
      if (kind != Junction::Roundabout && gap(a, b) < tau * .63) {
        auto extent = [&](Arm arm) {
          auto dir = unit(arm.angle);
          if (glm::dot(d, dir) < 0)
            return arm.half;
          return arm.half / std::max(.01, std::abs(glm::dot(d, left(dir))));
        };
        double road = std::max({extent(a), extent(b), 5.05});
        outerRadius = std::min(radius, std::lerp(road, radius, .13));
      }
      Sample x =
          end ? s[mid - 4] : Sample{center + (outerRadius - 1.2) * d, .09};
      Sample y =
          end ? s[mid - 5] : Sample{center + (outerRadius - 1.11) * d, .18};
      Sample z = end ? s[mid - 6] : Sample{center + outerRadius * d, .18};
      out.quad(out.meshes.sidewalks, inner, bevel, y, x, curb, end);
      out.quad(out.meshes.sidewalks, bevel, outer, z, y, sidewalk, end);
      inner = x;
      bevel = y;
      outer = z;
      if (!end) {
        perimeter.push_back(x);
        j.boundary.push_back(z.p);
      }
    }
  }
  if (!out.enabled)
    return j;
  auto &mesh = out.meshes.junctions;
  int rings = int(std::ceil(radius / 1.4));
  for (size_t i = 0; i < perimeter.size(); ++i) {
    auto a = perimeter[i], b = perimeter[(i + 1) % perimeter.size()];
    auto ring = [&](Sample edge, int k) {
      double t = double(k) / rings;
      return Sample{glm::mix(center, edge.p, t), std::lerp(.14, edge.lift, t)};
    };
    bool island = kind == Junction::Roundabout;
    out.triangle(mesh, {center, island ? .33 : .14}, ring(a, 1), ring(b, 1),
                 island ? Color{.14, .28, .08} : asphalt);
    for (int k = 1; k < rings; ++k)
      out.quad(mesh, ring(a, k), ring(a, k + 1), ring(b, k + 1), ring(b, k),
               island && k == 1 ? curb : asphalt);
  }
  return j;
}
} // namespace
Polygon exclusionZone(const Graph &g, const Intersection &j) {
  auto points = reservation(g.nodes.at(j.node).p, j.radius);
  for (const auto &e : g.edges)
    if (e.a == j.node || e.b == j.node)
      reserveArm(points, e, e.b == j.node, j.radius);
  return hull(points);
}
Marking marking(const Edge &edge, double metres, bool nearCrossing) {
  if (edge.road == Road::Path)
    return Marking::None;
  if (nearCrossing && edge.road != Road::Highway)
    return std::fmod(metres, .8) < .4 ? Marking::Crosswalk : Marking::None;
  if (edge.road <= Road::Collector && std::fmod(metres, 6.) < 3.)
    return Marking::CenterDash;
  return Marking::None;
}
Pavement pave(Graph &g, const Survey &sample,
              const std::function<bool(Point)> &emit) {
  Builder out{sample, {}};
  std::vector<std::vector<Arm>> arms(g.nodes.size());
  std::vector<std::array<double, 2>> clips(g.edges.size());
  std::vector<Intersection> junctions;
  for (unsigned i = 0; i < g.edges.size(); ++i) {
    auto &e = g.edges[i];
    if (e.line.size() < 2 || e.width < 2 || e.a == e.b ||
        g.nodes.at(e.a).p != e.line.front() ||
        g.nodes.at(e.b).p != e.line.back())
      throw std::invalid_argument("invalid road centerline");
    auto a = e.line[1] - e.line.front(),
         b = e.line[e.line.size() - 2] - e.line.back();
    arms[e.a].push_back({i, false, std::atan2(a.y, a.x), e.width * .5, 0.});
    arms[e.b].push_back({i, true, std::atan2(b.y, b.x), e.width * .5, 0.});
  }
  for (unsigned i = 0; i < arms.size(); ++i) {
    if (arms[i].size() < 2)
      continue;
    out.enabled = !emit || emit(g.nodes[i].p);
    junctions.push_back(junction(g, i, arms[i], out));
    for (auto &arm : arms[i])
      clips[arm.edge][arm.reverse] = arm.cut;
  }
  for (unsigned i = 0; i < g.edges.size(); ++i) {
    auto &e = g.edges[i];
    out.enabled = true;
    if (emit && !emit((e.line.front() + e.line.back()) * .5))
      continue;
    auto line = e.line;
    auto [a, b] = clips[i];
    auto last = line.size() - 1;
    line.front() += a * glm::normalize(line[1] - line[0]);
    line.back() += b * glm::normalize(line[last - 1] - line[last]);
    Point n = left(glm::normalize(e.line[1] - e.line[0]));
    double distance = 0.;
    for (size_t j = 1; j <= last; ++j) {
      auto delta = line[j] - line[j - 1];
      if (!(glm::dot(delta, e.line[j] - e.line[j - 1]) > 0))
        throw std::domain_error("junction exceeds road segment");
      double len = glm::length(delta);
      auto normal = left(delta) / len;
      auto miter = normal;
      if (j < last) {
        auto next = left(glm::normalize(line[j + 1] - line[j]));
        miter = (normal + next) / (1. + glm::dot(normal, next));
      }
      auto cross = [&](double t) {
        return std::min(j == 1 && a > 0 ? t : 1.e6,
                        j == last && b > 0 ? len - t : 1.e6);
      };
      auto section = [&](double t) {
        double u = t / len;
        return profile(glm::mix(line[j - 1], line[j], u), glm::mix(n, miter, u),
                       e.width * .5,
                       std::clamp(std::abs(cross(t) - 2.) - 1., 0., 1.));
      };
      auto r = section(0);
      for (double t = 0; t < len;) {
        auto z = t + (cross(t) < 4.5 ? .4 : 1.2);
        if (z > len - .02)
          z = len;
        auto s = section(z);
        double midPoint = .5 * (t + z), d = cross(midPoint);
        bool crossing = d > 1 && d < 3.;
        auto stripe = marking(e, crossing ? d : distance + midPoint, crossing);
        for (int k = 0; k < 2 * mid; ++k) {
          int index = std::min(std::abs(k - mid), std::abs(k + 1 - mid));
          auto color = index >= 3             ? band(index)
                       : e.road == Road::Path ? sidewalk
                                              : asphalt;
          if ((index <= 2 && stripe == Marking::Crosswalk) ||
              (index == 0 && stripe == Marking::CenterDash))
            color = paint;
          out.quad(index >= 4 ? out.meshes.sidewalks : out.meshes.streets, r[k],
                   s[k], s[k + 1], r[k + 1], color);
        }
        t = z;
        r = s;
      }
      distance += len;
      n = miter;
    }
  }
  for (auto *mesh :
       {&out.meshes.streets, &out.meshes.sidewalks, &out.meshes.junctions})
    if (!mesh->vertices.empty())
      mesh->finalize();
  g.intersections = std::move(junctions);
  return std::move(out.meshes);
}
} // namespace omg::city
