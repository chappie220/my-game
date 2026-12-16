#include "engine/settlement/roads.hpp"
#include "engine/settlement/paving_surface.hpp"
#include <algorithm>
#include <array>
#include <numbers>
#include <tuple>

namespace omg::city {
namespace {
using Color = glm::vec3;
constexpr Color asphalt{.083, .093, .105}, sidewalk=slabTint,
    shoulder{.15, .16, .17}, curb{.62, .59, .54};
constexpr double tau = 2 * std::numbers::pi;
Point left(Point p) { return {-p.y, p.x}; }
Point unit(double angle) { return {std::cos(angle), std::sin(angle)}; }
struct Sample {
  Point p;
  double lift;
  glm::vec2 uv{p};
  float lane{};
  float wear{1};
  float edgePaint{1};
};
struct Builder {
  const Survey &survey;
  const ForecourtAt &forecourt;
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
    const bool radial = &m == &meshes.junctions;
    const auto finish = radial ? Paving::junction : tint == curb ? Paving::kerb :
        tint == sidewalk ? Paving::slab : (tint == whitePaint || tint == yellowPaint) ? Paving::stripe : Paving::asphalt;
    const auto du = b.uv-a.uv, dv = c.uv-a.uv;
    const auto t = glm::vec4(glm::normalize((q-p)*dv.y - (r-p)*du.y), 1);
    auto add = [&](glm::vec3 v, const Sample &s) {
      m.indices.push_back(unsigned(m.vertices.size()));
      auto color=tint;
      if (finish==Paving::asphalt) {
        color.g*=s.edgePaint;
        color.b*=s.wear;
      }
      m.vertices.push_back({v, n, color, {s.lane, float(finish)}, s.uv, t});
    };
    add(p,a); add(q,b); add(r,c);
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
  void frontage(Sample a, Sample b) {
    if (!forecourt || !enabled) return;
    const auto direction = b.p - a.p;
    const auto start = forecourt(a.p, direction), end = forecourt(b.p, direction);
    // Reuse the exact outer chord, including corner fillets and lowered
    // landings. A single projected end forms a triangular return.
    a.lane = b.lane = 0.f;
    a.uv = glm::vec2(a.p);
    b.uv = glm::vec2(b.p);
    if (start && end)
      quad(meshes.sidewalks, b, a, {start->position,start->lift},
           {end->position,end->lift}, sidewalk);
    else if (start)
      triangle(meshes.sidewalks, b, a, {start->position,start->lift}, sidewalk);
    else if (end)
      triangle(meshes.sidewalks, b, a, {end->position,end->lift}, sidewalk);
  }
  // Trace the same profile around a corner and along its approach so
  // every joint has identical vertices at the two sides of the splice.
  void kerbstone(Sample toe, Sample rim, Sample endToe, Sample endRim, bool reverse, bool flip=false) {
    auto sampleKerb = [](Sample base, Sample top, KerbSection point) {
      return Sample{glm::mix(base.p, top.p, double(point.across)),
                    std::lerp(base.lift,top.lift,point.rise),
                    glm::mix(base.uv,top.uv,point.across),point.rise};
    };
    for (unsigned i = 1; i < std::size(kerbProfile); ++i) {
      const auto lower=kerbProfile[i-1], upper=kerbProfile[i];
      const auto a=reverse?upper:lower, b=reverse?lower:upper;
      quad(meshes.sidewalks,sampleKerb(toe,rim,a),sampleKerb(endToe,endRim,a),
           sampleKerb(endToe,endRim,b),sampleKerb(toe,rim,b),curb,flip);
    }
  }
};
constexpr int mid = 6;
using Row = std::array<Sample, 2 * mid + 1>;
// Shared station profile from right pavement to left pavement. The normal
// includes the miter scale when interpolating around an internal bend.
Row profile(Point p, Point normal, RoadSection section, double ramp = 1) {
  Row row;
  const double lane = section.lane;
  std::array<double, 7> offsets{0,    dividerHalf, .47 * lane, stopEdge * lane,
                                lane, lane + section.kerb, section.half};
  for (int i = -mid; i <= mid; ++i) {
    double x = offsets[std::abs(i)];
    double lift = section.roadHeight(x);
    if (std::abs(i) >= 5)
      lift = section.gutter + section.rise * ramp;
    row[i + mid] = {p + (i < 0 ? -x : x) * normal, lift};
  }
  return row;
}
// Keep the centre and gutter vertices shared with the ordinary profile.
// Inside the crossing each half starts with half a stripe (or half a gap)
// and ends with a full stripe followed by the unpainted gutter margin.
struct Station {
  Row row;
  double stopDistance;
  Zebra zebra;

  int half() const { return zebra.bars ? zebra.bars + 1 : 4; }
  Sample at(int k) const {
    if (!zebra.bars || !k) return row[mid + k];
    const auto &edge = row[mid + (k < 0 ? -4 : 4)];
    if (std::abs(k) == half()) return edge;
    const auto &center = row[mid];
    // Count inward from the last white edge. Odd counts split a white
    // bar at the crown, even counts split the intervening asphalt gap.
    const int i = std::abs(k);
    const int step = zebra.bars - i;
    const double offset = zebra.extent() - (step / 2) * zebra.pitch - (step % 2) * zebra.width;
    const double fraction = offset / std::abs(edge.uv.y);
    return {glm::mix(center.p, edge.p, fraction),
            std::lerp(center.lift, edge.lift, fraction),
            {center.uv.x, float(k < 0 ? -offset : offset)},
            float(edge.lane * fraction), center.wear, center.edgePaint};
  }
};

void carriageway(Builder &out, const Station &r, const Station &s,
                 Road road, Marking stripe, bool atStart) {
  auto &mesh = out.meshes.streets;
  if (r.zebra.bars != s.zebra.bars) {
    // Stitch the two ordered profiles in the unpainted approach. Consume
    // every lateral edge once, including the splits beside the crown.
    int i = -r.half(), j = -s.half();
    while (i < r.half() || j < s.half()) {
      const auto a = r.at(i), b = s.at(j);
      if (j == s.half() || (i < r.half() && r.at(i+1).lane < s.at(j+1).lane))
        out.triangle(mesh, a, b, r.at(++i), asphalt);
      else
        out.triangle(mesh, a, b, s.at(++j), asphalt);
    }
    return;
  }
  for (int k = -r.half(); k < r.half(); ++k) {
    const int band = std::min(std::abs(k), std::abs(k + 1));
    const bool gutter = band == r.half() - 1;
    auto color = gutter ? shoulder : road == Road::Path ? sidewalk : asphalt;
    if ((stripe == Marking::Crosswalk && (r.zebra.bars - band) % 2 == 1) ||
        (stripe == Marking::StopLine && !gutter && (band == 0 || (k >= 0) == atStart)))
      color = whitePaint;
    if ((stripe == Marking::CenterDash || stripe == Marking::CenterSolid) && band == 0)
      color = yellowPaint;
    out.quad(color == sidewalk ? out.meshes.sidewalks : mesh,
             r.at(k), s.at(k), s.at(k+1), r.at(k+1), color);
  }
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
  // The four-metre setback plus the class-dependent sight leg protect
  // the crossing and stop line on both sidewalk edges. Convex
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
// The control length reproduces a circular fillet for equal setbacks. With
// unequal widths the cubic still meets both street edges tangentially.
Point arc(Point p, Point q, Point enter, Point exit, double turn, double t) {
  const double c = std::cos(.25 * turn);
  const double handle = glm::distance(p, q) / (3. * c * c);
  const double u = 1. - t;
  return glm::mix(p, q, t * t * (3. - 2. * t)) +
         3. * handle * t * u * (u * enter - t * exit);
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
    return profile(center + a.cut * d, left(d), RoadSection::surveyed(a.half));
  };
  std::vector<Sample> perimeter;
  for (unsigned i = 0; i < arms.size(); ++i) {
    auto &a = arms[i], &b = next(i);
    auto r = cap(a), s = cap(b);
    j.boundary.push_back(r.front().p);
    j.boundary.push_back(r.back().p);
    for (int k = mid - 4; k <= mid + 4; ++k)
      perimeter.push_back(r[k]);
    const double angle = gap(a, b);
    const double turn = angle - .5 * tau;
    const auto enter = -unit(a.angle), exit = unit(b.angle);
    const bool outside = turn > 0 || kind == Junction::Roundabout;
    const auto radial = unit(a.angle + .5 * angle);
    auto fillet = [&](int index, double t) {
      const Point p = r[mid + index].p, q = s[mid - index].p;
      if (kind != Junction::Roundabout && std::abs(turn) < 1.e-10)
        return glm::mix(p, q, t);
      if (!outside)
        return arc(p, q, enter, exit, turn, t);
      // An outside bend or an island needs two arcs. Route them through
      // a station on the bisector, with the same tangent on either side.
      const auto depth = .5 * (glm::distance(p, r.back().p) +
                               glm::distance(q, s.front().p));
      const auto crown = kind == Junction::Roundabout
                             ? radius
                             : std::lerp(.5 * (a.half + b.half), radius,
                                         std::sin(.5 * turn));
      const auto middle = center + radial * (crown - depth);
      if (t < .5)
        return arc(p, middle, enter, left(radial), .5 * turn, 2. * t);
      return arc(middle, q, left(radial), exit, .5 * turn, 2. * t - 1.);
    };
    // Bound the change in direction per section, even on tight corners.
    const int steps = std::max(8, int(std::ceil(std::abs(turn) * 9.)));
    Sample inner = r[mid + 4], bevel = r[mid + 5], outer = r[mid + 6];
    double station = 0.;
    auto chart = [&](Sample &toe, Sample &rim, Sample &edge) {
      toe.uv = {station, 0};
      rim.uv = {station, glm::distance(toe.p, rim.p)};
      edge.uv = {station, glm::distance(toe.p, edge.p)};
    };
    chart(inner, bevel, outer);
    for (int k = 1; k <= steps; ++k) {
      double t = double(k) / steps;
      Sample x{fillet(4, t), .09};
      Sample y{fillet(5, t), .18};
      Sample z{fillet(6, t), .18};
      station -= glm::distance(inner.p, x.p);
      chart(x, y, z);
      out.kerbstone(inner, bevel, x, y, true);
      out.quad(out.meshes.sidewalks, bevel, outer, z, y, sidewalk);
      out.frontage(outer, z);
      inner = x;
      bevel = y;
      outer = z;
      if (k < steps) {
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
static bool divided(const Edge &edge) {
  // A service link can inherit a full two-way through reservation.
  return edge.road != Road::Path && edge.width >= 8.;
}
Marking marking(const Edge &edge, double station, double stopDistance) {
  if (edge.road == Road::Path) return Marking::None;
  if (stopDistance < 0.) {
    if (stopDistance >= -stopThickness) return Marking::StopLine;
    if (stopDistance <= -stopThickness - stopGap &&
        stopDistance >= Crossings::start - Crossings::stopEnd) return Marking::Crosswalk;
    return Marking::None;
  }
  if (divided(edge)) {
    if (stopDistance < solidLength) return Marking::CenterSolid;
    if (stopDistance >= solidLength + 2. && std::fmod(station, 6.) < 3.) return Marking::CenterDash;
  }
  return Marking::None;
}
Pavement pave(Graph &g, const Survey &sample,
              const std::function<bool(Point)> &emit) {
  return paveWithProfile(g, sample, emit, [](const Edge &e, size_t, Point) {
    return RoadSection::surveyed(e.width * .5);
  });
}

Pavement paveWithProfile(Graph &g, const Survey &sample,
                         const std::function<bool(Point)> &emit,
                         const SectionAt &design, std::optional<ProfileCuts> cuts,
                         const ForecourtAt &forecourt) {
  Builder out{sample, forecourt, {}};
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
    // Both approaches share the dropped curb, zebra and stop-line stations.
    std::vector<double> stations;
    double length = 0.;
    for (size_t j = 1; j <= last; ++j) {
      if (cuts && cuts->edge == e.id && cuts->segment == j) {
        const auto direction = glm::normalize(line[j] - line[j-1]);
        for (Point point : cuts->positions)
          stations.push_back(length + glm::dot(point - line[j-1], direction));
      }
      length += glm::distance(line[j - 1], line[j]);
    }
    const Crossings crossings(e.road, length, a, b);
    // A dash split must never displace a nearby stop or ramp cut.
    const auto customCuts = stations.size();
    if (divided(e)) {
      for (double t = 3.; t < length; t += 3.) {
        if (crossings.marked && crossings.distance(t) <= Crossings::stopEnd + solidLength) continue;
        if (std::none_of(stations.begin(), stations.begin()+customCuts,
                         [t](double x) { return t <= x + .02 && x <= t + .02; }))
          stations.push_back(t);
      }
    }
    auto approach = [&](bool reverse) {
      for (double t : {.15, .3, .45, Crossings::start, Crossings::end,
                       4.35, 4.5, 4.65, 4.8, Crossings::stop, Crossings::stopEnd,
                       Crossings::stopEnd + solidLength, Crossings::stopEnd + solidLength + 2.})
        stations.push_back(reverse ? length - t : t);
    };
    if (crossings.marked && crossings.first) approach(false);
    if (crossings.marked && crossings.last) approach(true);
    std::ranges::sort(stations);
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
      auto section = [&](double t) {
        double u = t / len;
        const double d = crossings.distance(distance + t);
        const double ramp = crossings.ramp(distance + t);
        const auto center = glm::mix(line[j - 1], line[j], u);
        const auto shape = design(e,j,center);
        auto row = profile(center,glm::mix(n,miter,u),shape,ramp);
        const auto axis = glm::mix(n, miter, u);
        for (auto &v : row) {
          const auto offset = glm::dot(v.p - row[mid].p, axis) / glm::dot(axis,axis);
          v.uv = {distance+t, offset};
          v.lane = float(offset/shape.lane);
          v.wear = float(glm::smoothstep(0.,3.,d));
        }
        // Restrict the dense lateral splits to the zebra itself. The
        // ordinary profile has the outer edge of the white shoulder line.
        const bool striped = crossings.marked && d >= Crossings::start - .02 &&
                             d <= Crossings::end + .02;
        return Station{row, shape.stopDistance,
                       striped ? Zebra::fit(shape.lane) : Zebra{}};
      };
      auto r = section(0);
      for (double t = 0; t < len;) {
        // Snap splits within two centimetres of a miter to the miter itself.
        const auto split = std::ranges::upper_bound(stations, distance + t + .02);
        const auto next = split == stations.end() ? len : std::min(len, *split - distance);
        const double z = next - t > 1.22 ? t + 1.2 : next > len - .02 ? len : next;
        auto s = section(z);
        const double midPoint = distance + .5 * (t + z);
        const double d = crossings.distance(midPoint);
        const double stop = crossings.marked ? d - Crossings::stopEnd :
                            std::numeric_limits<double>::infinity();
        const double block = .5 * (r.stopDistance + s.stopDistance);
        const bool atStart = a > 0 && (b == 0 || midPoint < .5 * length);
        // The district owns its mid-block white paint. Both paths share
        // the solid approach and the exact stop cut, with no vertex fade.
        const auto stripe = block < 0. ? Marking::None : marking(e, midPoint, std::min(stop, block));
        for (auto *row : {&r.row, &s.row})
          for (auto &v : *row) v.edgePaint = stop >= 0. && block >= 0. ? 1.f : 0.f;
        carriageway(out, r, s, e.road, stripe, atStart);
        for (int side : {-1, 1}) {
          const int toe = mid + 4 * side, rim = mid + 5 * side;
          out.kerbstone(r.row[toe], r.row[rim], s.row[toe], s.row[rim], side < 0);
          const int k = side < 0 ? 0 : rim;
          const bool warning = stripe == Marking::Crosswalk || block < -stopThickness - stopGap;
          auto slab = [&](const Row &row, int index) {
            auto v = row[index];
            v.lane = warning ? 1.f + float(glm::distance(v.p, row[rim].p)) : 0.f;
            return v;
          };
          out.quad(out.meshes.sidewalks, slab(r.row,k), slab(s.row,k),
                   slab(s.row,k+1), slab(r.row,k+1), sidewalk);
          if (side < 0) out.frontage(r.row.front(), s.row.front());
          else out.frontage(s.row.back(), r.row.back());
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
