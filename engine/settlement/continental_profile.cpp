#include "engine/settlement/continental_highway.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

namespace omg::city {
namespace {
using D = glm::dvec3;
using Controls = std::vector<D>;
using World = planet::Definition;

struct Standard {
  double halfWidth, minRadius, unitCost;
};
// Pavement excludes the shoulder/verge reservation of AccessNetwork.
// Radius limits are the local alignHighway limits in metres.
Standard design(Road road) {
  const double radius = highwayRules(road).radius;
  switch (road) {
  case Road::Highway:
    return {12., radius, 12.};
  case Road::Arterial:
    return {8., radius, 6.};
  case Road::Collector:
    return {5., radius, 4.};
  case Road::Local:
  case Road::Service:
  case Road::Path:
    throw std::logic_error("non-continental road");
  }
  std::unreachable();
}

double arc(D a, D b, double radius) {
  return radius * std::atan2(glm::length(glm::cross(a, b)), glm::dot(a, b));
}
// Keep true course changes but remove redundant probes on the same great
// circle before reserving the tangent length of a bend.
void append(Controls &p, D next) {
  if (p.size() >= 2) {
    const auto a = p[p.size() - 2], b = p.back();
    const auto u = glm::normalize(glm::cross(a, b));
    const auto v = glm::normalize(glm::cross(b, next));
    if (glm::length(u - v) < 1.e-7)
      p.pop_back();
  }
  p.push_back(next);
}

struct Probe {
  D up;
  double x;
  planet::RoadSample terrain;
  bool channel{};
};
using Track = std::vector<Probe>;

// Near-city engineering, thalwegs, steep relief and coastal margins are
// resolved more finely than the interior of a plateau.
void refine(const World &w, Track &out, Probe b, D destination) {
  const auto a = out.back();
  const auto &p = a.terrain, &q = b.terrain;
  const double ds = b.x - a.x;
  const bool coast = std::min(p.height, q.height) < 25.;
  const bool relief = std::abs(q.height - p.height) > .038 * ds ||
                      std::max(p.incision, q.incision) > .85f;
  const bool urban =
      a.x < 2100. || glm::distance(b.up, destination) * w.radius < 2100.;
  if (ds > (urban ? 50. : coast ? 80. : relief ? 120. : 245.)) {
    auto m = glm::normalize(a.up + b.up);
    refine(w, out, {m, .5 * (a.x + b.x), planet::roadSample(w, m)},
           destination);
    refine(w, out, b, destination);
    return;
  }
  // Test each final chord, including those introduced by a circular bend.
  // Return a wet witness to the coastal rerouter, never a bridge proposal.
  auto mid = glm::normalize(a.up + b.up);
  auto sample = planet::roadSample(w, mid);
  if (sample.ocean())
    out.push_back({mid, .5 * (a.x + b.x), sample});
  out.push_back(b);
}

Track survey(const World &w, const Controls &p, Standard rule,
             double targetRadius, std::vector<double> &turns) {
  assert(p.size() >= 2);
  double total = 0;
  for (size_t i = 1; i < p.size(); ++i)
    total += arc(p[i - 1], p[i], w.radius);
  Track out;
  turns.assign(p.size(), 0.);
  out.reserve(size_t(total / 350.) + 128);
  out.push_back({p.front(), 0, planet::roadSample(w, p.front())});
  auto add = [&](D up) {
    double ds = arc(out.back().up, up, w.radius);
    assert(ds > 0.);
    refine(w, out, {up, out.back().x + ds, planet::roadSample(w, up)},
           p.back());
  };
  for (size_t i = 1; i + 1 < p.size(); ++i) {
    // Circular fillet in the vertex tangent plane. The gnomonic inverse
    // maps both tangent lines exactly back onto the incoming great circles.
    D b = p[i];
    D u = glm::normalize(glm::cross(glm::cross(p[i - 1], b), b));
    D v = glm::normalize(glm::cross(glm::cross(b, p[i + 1]), b));
    double angle = std::atan2(glm::length(glm::cross(u, v)), glm::dot(u, v));
    double factor = std::tan(angle * .5);
    double trim =
        .48 * std::min(arc(p[i - 1], b, w.radius), arc(b, p[i + 1], w.radius));
    double radius = std::min(targetRadius, trim / factor);
    if (radius < rule.minRadius)
      throw std::runtime_error(
          std::format("insufficient bend radius {} for {} rad", radius, angle));
    D n = glm::normalize(v - u * glm::dot(u, v));
    D start = b * w.radius - u * (radius * factor);
    auto count = unsigned(std::ceil(angle / .115));
    for (unsigned k = 0; k <= count; ++k) {
      double t = angle * k / count;
      add(glm::normalize(start +
                         radius * (u * std::sin(t) + n * (1. - std::cos(t)))));
      if (k == count / 2)
        turns[i] = out.back().x;
    }
  }
  add(p.back());
  turns.back() = out.back().x;
  return out;
}

// Extend a steep direct connection by two return bends on a hillside.
// Compare dry alternatives on both flanks by the integrated excavation
// needed along the end-to-end grade, including the fillet landings.
Track extend(const World &w, const Track &shortest, Standard rule,
             double rise) {
  auto a = shortest.front().up, b = shortest.back().up;
  auto side = glm::normalize(glm::cross(a, b));
  const auto length = arc(a, b, w.radius);
  const double need = std::max(3. * rule.minRadius,
                               (rise / .043 - length) * .5 + rule.minRadius);
  Track best;
  std::vector<double> turns;
  double cost = std::numeric_limits<double>::infinity();
  for (double scale : {1., 1.3, 1.8, 2.5}) {
    for (double sign : {-1., 1.}) {
      auto offset = side * (sign * scale * need / w.radius);
      auto alt = survey(
          w, {a, glm::normalize(a + offset), glm::normalize(b + offset), b},
          rule, rule.minRadius * 1.25, turns);
      auto span = alt.back().x;
      if (rise > .044 * span ||
          std::ranges::any_of(alt, [](auto &s) { return s.terrain.ocean(); }))
        continue;
      double effort = span;
      for (unsigned i = 1; i < alt.size(); ++i) {
        auto z = std::lerp(alt.front().terrain.height,
                           alt.back().terrain.height, alt[i].x / span);
        effort += .02 * std::abs(alt[i].terrain.height - z) *
                  (alt[i].x - alt[i - 1].x);
      }
      if (effort < cost) {
        cost = effort;
        best = std::move(alt);
      }
    }
    if (!best.empty())
      return best;
  }
  throw std::runtime_error("no dry switchback on either flank");
}

// Optimise intermediate passes between distant regional controls. Compare
// alternate traverses on the actual terrain, before fitting the bend radii.
// Use two colours so adjacent passes never move against stale neighbours.
Controls passes(const World &w, const Controls &coarse) {
  Controls path{coarse.front()};
  for (size_t i = 1; i < coarse.size(); ++i) {
    D a = coarse[i - 1], b = coarse[i];
    auto count = unsigned(std::ceil(arc(a, b, w.radius) / 28000.));
    for (unsigned k = 1; k < count; ++k)
      path.push_back(glm::normalize(glm::mix(a, b, double(k) / count)));
    path.push_back(b);
  }
  auto cost = [&](D a, D b) {
    double length = arc(a, b, w.radius);
    double total = length;
    auto prev = planet::roadSample(w, a);
    for (int i = 1; i <= 10; ++i) {
      auto s = planet::roadSample(w, glm::normalize(glm::mix(a, b, i * .1)));
      if (s.ocean())
        return std::numeric_limits<double>::infinity();
      double rise = std::abs(s.height - prev.height);
      total += rise * 3. + std::max(0., rise - .0045 * length) * 12. +
               .015 * length * s.incision;
      prev = s;
    }
    return total;
  };
  for (unsigned first : {1, 2}) {
    for (size_t i = first; i + 1 < path.size(); i += 2) {
      D a = path[i - 1], b = path[i], c = path[i + 1];
      double span = std::min(arc(a, b, w.radius), arc(b, c, w.radius));
      if (span < 6500.)
        continue;
      D side = glm::normalize(glm::cross(a, c));
      double best = cost(a, b) + cost(b, c);
      D selected = b;
      for (double shift : {-.30, -.13, .13, .30}) {
        D p = glm::normalize(b + side * (shift * span / w.radius));
        double value = cost(a, p) + cost(p, c);
        if (value < best) {
          best = value;
          selected = p;
        }
      }
      if (selected == b)
        continue;
      // Check a candidate at coastal resolution before relinquishing the
      // original dry leg. The final fillet survey handles tidal notches.
      auto land = [&](D from, D to) {
        unsigned n = unsigned(std::ceil(arc(from, to, w.radius) / 300.));
        for (unsigned j = 1; j < n; ++j)
          if (planet::roadSample(
                  w, glm::normalize(glm::mix(from, to, double(j) / n)))
                  .ocean())
            return false;
        return true;
      };
      if (land(a, selected) && land(selected, c))
        path[i] = selected;
    }
  }
  Controls result;
  for (auto p : path)
    append(result, p);
  return result;
}

Track horizontal(const World &w, const ContinentalRoute &r, Standard rule) {
  Controls controls;
  for (auto p : r.path)
    append(controls, p);
  controls = passes(w, controls);
  double radius = 6500.;
  std::vector<double> turns;
  for (unsigned attempt = 0; attempt < 12; ++attempt) {
    auto t = survey(w, controls, rule, radius, turns);
    auto wet =
        std::ranges::find_if(t, [](auto &s) { return s.terrain.ocean(); });
    if (wet == t.end()) {
      double rise =
          std::abs(t.front().terrain.height - t.back().terrain.height);
      if (rise > .044 * t.back().x)
        return extend(w, t, rule, rise);
      return t;
    }
    // A generous fillet may clip a headland even on a dry polygonal route.
    if (radius > rule.minRadius * 1.01) {
      radius = rule.minRadius * 1.01;
      continue;
    }
    auto a = wet, b = wet;
    while (a != t.begin() && (wet->x - a->x < 2000. || a->terrain.ocean()))
      --a;
    while (b + 1 != t.end() && (b->x - wet->x < 2000. || b->terrain.ocean()))
      ++b;
    if (a->x <= 400.)
      a = t.begin();
    if (t.back().x - b->x <= 400.)
      b = t.end() - 1;
    auto reroute = coastalDetour(w, a->up, b->up);
    if (!reroute)
      break;
    // Keep the original approach controls. Feeding already-rounded
    // stations back as corners would apply a second fillet to every arc.
    Controls revised;
    for (size_t i = 0; i < turns.size(); ++i)
      if (turns[i] < a->x - 400.)
        append(revised, controls[i]);
    for (auto p : *reroute)
      append(revised, p);
    for (size_t i = 0; i < turns.size(); ++i)
      if (turns[i] > b->x + 400.)
        append(revised, controls[i]);
    controls = std::move(revised);
  }
  throw std::runtime_error(
      std::format("no dry coastal alignment for {}", r.edge.id));
}

// The upper and lower Lipschitz envelopes are respectively the least-fill
// and least-cut profiles that never cross the terrain. Each is propagated
// in two linear passes. Both respect the end elevation cones and all river
// headrooms. Their convex combinations are feasible paths through the DAG
// even where no pair of natural surface candidates can be connected.
struct Band {
  double crest, valley, floor, ceiling;
};
struct Choice {
  double z, cost, grade;
  unsigned prev;
};
using Layer = std::array<Choice, 5>;
std::vector<double> vertical(Track &t) {
  const auto n = unsigned(t.size());
  const auto length = t.back().x;
  constexpr double g = .044;
  // A river may extend into a town. Solve the minimum grade-separated
  // approach levels first, rather than revoking the channel near an anchor.
  double start = t.front().terrain.height, end = t.back().terrain.height;
  for (auto &s : t) {
    s.channel = s.terrain.channel();
    if (!s.channel)
      continue;
    double deck = s.terrain.height + channelHeadroom + girderDepth;
    start = std::max(start, deck - g * s.x);
    end = std::max(end, deck - g * (length - s.x));
  }
  const double gradeLimit = highwayRules(Road::Highway).grade - .00005;
  std::vector<Band> bands;
  bands.reserve(n);
  for (unsigned i = 0; i < n; ++i) {
    auto &s = t[i];
    auto h = s.terrain.height;
    auto lo = std::max({0., start - g * s.x, end - g * (length - s.x)});
    auto hi = std::min(start + g * s.x, end + g * (length - s.x));
    if (s.channel)
      lo = std::max(lo, h + channelHeadroom + girderDepth);
    bands.push_back({h, h, lo, hi});
  }
  auto propagate = [&](unsigned to, unsigned from) {
    auto step = g * std::abs(t[to].x - t[from].x);
    auto &p = bands[to], &q = bands[from];
    p.crest = std::max(p.crest, q.crest - step);
    p.valley = std::min(p.valley, q.valley + step);
    p.floor = std::max(p.floor, q.floor - step);
  };
  for (unsigned i = 1; i < n; ++i)
    propagate(i, i - 1);
  for (unsigned i = n - 1; i > 0; --i)
    propagate(i - 1, i);
  std::vector<Layer> layers(n);
  for (unsigned i = 0; i < n; ++i) {
    auto b = bands[i];
    auto h = t[i].terrain.height;
    auto &layer = layers[i];
    for (unsigned j = 0; j < layer.size(); ++j) {
      // Also let unmodified terrain compete, at the full open road limit.
      auto z = j == 4 ? h : std::lerp(b.valley, b.crest, j / 3.);
      z = std::min(b.ceiling, std::max(z, b.floor));
      auto &c = layer[j];
      c = {z, 0., 0., 0};
      if (!i)
        continue;
      double dx = t[i].x - t[i - 1].x;
      c.cost = std::numeric_limits<double>::infinity();
      auto depth = std::abs(z - h);
      for (unsigned k = 0; k < layer.size(); ++k) {
        const auto &a = layers[i - 1][k];
        double grade = (z - a.z) / dx;
        if (std::abs(grade) > gradeLimit)
          continue;
        if (std::abs(grade) > .045 &&
            (h - z >= 3. || t[i - 1].terrain.height - a.z >= 3.))
          continue;
        double work = .096 * std::min(depth, 12.) + .012 * depth;
        double bend = grade - a.grade;
        double cost =
            a.cost + dx * (work + 35. * grade * grade) + 2800. * bend * bend;
        if (cost < c.cost)
          c = {z, cost, grade, k};
      }
    }
  }
  std::vector<double> road(n);
  auto &last = layers.back();
  auto j = unsigned(std::ranges::min_element(last, {}, &Choice::cost) -
                    last.begin());
  if (!std::isfinite(last[j].cost))
    throw std::runtime_error("infeasible mountain profile");
  for (unsigned i = n; i > 0;) {
    auto &k = layers[--i][j];
    road[i] = k.z;
    j = k.prev;
  }
  return road;
}

void crossings(ContinentalRoute &r, const Track &t,
               std::span<const double> road) {
  const auto n = unsigned(t.size());
  auto delta = [&](unsigned i) { return road[i] - t[i].terrain.height; };
  for (unsigned i = 1; i + 1 < n;) {
    if (std::abs(delta(i)) < 3.) {
      ++i;
      continue;
    }
    const bool cut = delta(i) < 0;
    auto a = i;
    double relief = 0.;
    double headroom = std::numeric_limits<double>::infinity();
    while (i + 1 < n && (cut ? -delta(i) : delta(i)) >= 3.) {
      relief = std::max(relief, std::abs(delta(i)));
      if (t[i].channel)
        headroom = std::min(headroom, delta(i));
      ++i;
    }
    const bool river = std::isfinite(headroom);
    if (cut ? relief < 13. : (!river && relief < 8.))
      continue;
    Structure s{};
    // Include a landing on each side. At a direct cut-to-fill transition
    // both works share one station, never the same incoming edge.
    s.first = a - 1;
    if (r.nodes[a].incoming != Crossing::Surface)
      s.first = a;
    s.last = i;
    s.meters = r.nodes[i].distance - r.nodes[s.first].distance;
    if (cut) {
      if (s.meters < 80.)
        continue;
      // Project both central portals onto the surveyed profile and
      // measure the minimum over the whole piecewise-linear core.
      s.clearance = 5.;
      auto from = r.nodes[s.first].distance + .35 * s.meters;
      auto to = r.nodes[s.last].distance - .35 * s.meters;
      s.cover = std::numeric_limits<double>::infinity();
      for (unsigned k = s.first + 1; k <= s.last; ++k) {
        auto x = r.nodes[k - 1].distance, y = r.nodes[k].distance;
        if (y < from || x > to)
          continue;
        for (auto d : {std::max(from, x), std::min(to, y)}) {
          auto z = -std::lerp(delta(k - 1), delta(k), (d - x) / (y - x));
          s.cover = std::min(s.cover, z - s.clearance);
        }
      }
      if (s.cover < 8.)
        continue;
    }
    s.kind = cut                ? Crossing::Tunnel
             : river            ? Crossing::RiverBridge
             : s.meters >= 450. ? Crossing::Viaduct
                                : Crossing::ValleyBridge;
    s.id = derive(derive(r.edge.id, 841, s.first), unsigned(s.kind), s.last);
    for (unsigned k = s.first + 1; k <= s.last; ++k) {
      auto &p = r.nodes[k];
      p.incoming = s.kind;
      s.grade = std::max(s.grade, std::abs(p.grade));
    }
    if (cut) {
      s.fans = unsigned(std::ceil(s.meters / 250.));
      s.drains = unsigned(std::ceil(s.meters / 150.));
      s.exits.push_back(s.first);
      for (unsigned k = s.first + 1; k < s.last; ++k)
        if (r.nodes[k + 1].distance - r.nodes[s.exits.back()].distance > 250.)
          s.exits.push_back(k);
      s.exits.push_back(s.last);
      ++r.edge.tunnels;
    } else {
      s.clearance = river ? headroom - girderDepth : relief;
      s.spans = unsigned(std::ceil(s.meters / 150.));
      s.span = s.meters / s.spans;
      ++r.edge.bridges;
    }
    r.structures.push_back(std::move(s));
  }
  r.edge.bridge = r.edge.bridges != 0;
}
} // namespace

void engineerHighway(const planet::Definition &world, ContinentalRoute &r) {
  auto rule = design(r.edge.road);
  if (r.path.size() < 2)
    throw std::invalid_argument("missing highway controls");
  for (size_t i = 0; i < r.path.size(); ++i)
    if (!(std::abs(glm::dot(r.path[i], r.path[i]) - 1.) < 1.e-9) ||
        (i && !(glm::length(glm::cross(r.path[i - 1], r.path[i])) > 1.e-12)))
      throw std::invalid_argument("invalid or coincident highway controls");
  auto t = horizontal(world, r, rule);
  auto road = vertical(t);
  auto &e = r.edge;
  r.nodes.resize(t.size());
  r.structures.clear();
  e.meters = e.cost = 0;
  e.tunnels = e.bridges = 0;
  for (size_t i = 0; i < t.size(); ++i) {
    auto &a = t[i];
    auto &node = r.nodes[i];
    double grade = 0.;
    if (i) {
      double dx = a.x - t[i - 1].x, dz = road[i] - road[i - 1];
      grade = dz / dx;
      e.meters += std::hypot(
          dx * (1. + .5 * (road[i] + road[i - 1]) / world.radius), dz);
    }
    node = {a.up * (world.radius + road[i]),
            {},
            a.up,
            e.meters,
            grade,
            rule.halfWidth,
            a.terrain.height,
            Crossing::Surface};
  }
  crossings(r, t, road);
  for (size_t i = 0; i < t.size(); ++i) {
    auto &p = r.nodes[i];
    auto before = i ? i - 1 : i, after = i + 1 < t.size() ? i + 1 : i;
    p.tangent =
        glm::normalize(r.nodes[after].position - r.nodes[before].position);
    const auto depth = std::abs(road[i] - t[i].terrain.height);
    const auto rate = p.incoming == Crossing::Surface  ? 1. + .096 * depth
                      : p.incoming == Crossing::Tunnel ? 2.2 + .02 * depth
                                                       : 1.8 + .02 * depth;
    e.cost += (p.distance - r.nodes[before].distance) * rule.unitCost *
              (rate + 35. * p.grade * p.grade);
  }
}
} // namespace omg::city
