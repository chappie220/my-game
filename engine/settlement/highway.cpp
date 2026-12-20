#include "engine/settlement/highway.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace omg::city {
HighwayRules highwayRules(Road road) {
  switch (road) {
  case Road::Highway:
    return {.07, 125, 1.};
  case Road::Arterial:
    return {.10, 65, 1.2};
  case Road::Collector:
    return {.11, 40, 1.6};
  case Road::Local:
    return {.12, 22, 2.3};
  case Road::Service:
  case Road::Path:
    throw std::invalid_argument("unsupported alignment road");
  }
  std::unreachable();
}
namespace {
constexpr double inf = std::numeric_limits<double>::infinity();
using D = glm::dvec3;
struct Station {
  Point p;
  Ground g;
};
using Track = std::vector<Station>;
bool channel(const Ground &g) { return g.water >= .5 || g.river >= .5; }
bool landing(const Ground &g) {
  return g.stability >= .32 && g.flood < .8 && !channel(g);
}
using Rules = HighwayRules;
double surface(const Station &a, const Station &b, Rules r) {
  auto &g = b.g;
  double step = glm::distance(b.p, a.p), rise = g.height - a.g.height;
  double slope = std::abs(rise) / step;
  if (!landing(g) || g.slope > .22 || slope > r.grade)
    return inf;
  return step * (1. + 35 * slope * slope + 2.5 * g.flood + .5 * g.vegetation +
                 .7 * (1. - g.stability) + 1.5 * g.slope +
                 10 * std::abs(g.curvature)) +
         2 * std::max(0., rise);
}
double surfaceCost(const Track &track, Rules r) {
  double cost = 0;
  for (unsigned k = 1; k < track.size(); ++k) {
    cost += surface(track[k - 1], track[k], r);
    if (k > 1) {
      auto a = track[k - 1].p - track[k - 2].p, b = track[k].p - track[k - 1].p;
      double curvature = 2 * std::abs(a.x * b.y - a.y * b.x) /
                         (glm::length(a) * glm::length(b) * glm::length(a + b));
      if (curvature * r.radius > 1.)
        return inf;
      cost += glm::length(b) * curvature * r.radius * .25;
    }
  }
  return cost;
}
struct Arc {
  unsigned first{}, last{};
  Crossing kind{};
  double cost{}, lift{}, clearance{}, cover{}, leak{};
};
double elevation(const Track &t, const Arc &arc, unsigned k) {
  double u = double(k - arc.first) / (arc.last - arc.first);
  return std::lerp(t[arc.first].g.height, t[arc.last].g.height, u) +
         arc.lift * 4 * u * (1. - u);
}
Arc structure(const Track &t, unsigned i, unsigned j, double step, Rules r) {
  Arc arc{i, j, Crossing::Surface, inf};
  const double span = (j - i) * step,
               grade = std::abs(t[j].g.height - t[i].g.height) / span;
  const double mid = t[(i + j) / 2].g.height - elevation(t, arc, (i + j) / 2);
  if (mid > 0.) {
    if (mid < 13 || span < 80 || span > 4000 || grade > .045 ||
        r.structure > 2.)
      return arc;
    double cover = inf, risk = 0., leak = 0.;
    for (unsigned k = i; k <= j; ++k) {
      auto &g = t[k].g;
      double depth = g.height - elevation(t, arc, k);
      if (!landing(g) || g.groundwater < .3 || depth < -.05)
        return arc;
      if (k - i >= (j - i) * .35 && j - k >= (j - i) * .35) {
        cover = std::min(cover, depth - 5.);
        if (cover < 8.)
          return arc;
      }
      risk += 1. - g.stability;
      leak += std::max(0., depth - g.groundwater);
    }
    arc.kind = Crossing::Tunnel;
    arc.cover = cover;
    arc.leak = leak / (j - i + 1.);
    arc.clearance = 5;
    arc.cost = r.structure * (130. + span * (2.2 + 1.5 * risk / (j - i + 1.) +
                                             .02 * arc.leak + 7. * grade));
  } else {
    if (span > 1200 || grade > r.grade ||
        (mid > -.1 && !channel(t[(i + j) / 2].g)))
      return arc;
    double water = 0., maxDepth = 0., clearance = inf;
    for (unsigned k = i + 1; k < j; ++k) {
      auto &g = t[k].g;
      // Solve the lift against the unraised chord at every station.
      double depth =
          std::lerp(t[i].g.height, t[j].g.height, double(k - i) / (j - i)) -
          g.height;
      if (depth < -.1 || depth > 120)
        return arc;
      maxDepth = std::max(maxDepth, depth);
      if (channel(g)) {
        double u = double(k - i) / (j - i);
        water += step;
        arc.lift = std::max(arc.lift, (4. - depth) / (4 * u * (1. - u)));
        if (grade + 4 * arc.lift / span > r.grade)
          return arc;
      }
    }
    if (!water && maxDepth < 8)
      return arc;
    if (water) {
      for (unsigned k = i + 1; k < j; ++k)
        if (channel(t[k].g))
          clearance = std::min(clearance, elevation(t, arc, k) - t[k].g.height);
    } else
      clearance = maxDepth;
    arc.clearance = clearance;
    arc.kind = water         ? Crossing::RiverBridge
               : span >= 450 ? Crossing::Viaduct
                             : Crossing::ValleyBridge;
    arc.cost = r.structure *
               (70 + span * (1.8 + .02 * (maxDepth + arc.lift) + 6 * grade) +
                .6 * water);
  }
  return arc;
}
// A forward DAG along the direct grade line. State bits indicate which
// structure classes were used. Lateral bypasses compete as complete routes.
struct Record {
  double cost{inf};
  unsigned previous{};
  Arc arc;
};
void solve(Alignment &a, const Track &t, double step, Rules rule,
           std::vector<Arc> &chosen) {
  const unsigned n = t.size() - 1;
  std::vector<std::array<Record, 4>> states(n + 1);
  states[0][0].cost = 0;
  for (unsigned i = 0; i < n; ++i) {
    if (std::ranges::all_of(states[i],
                            [](auto &s) { return !std::isfinite(s.cost); }))
      continue;
    auto relax = [&](Arc arc, unsigned flag) {
      for (unsigned mode = 0; mode < 4; ++mode) {
        auto &dest = states[arc.last][mode | flag];
        double cost = states[i][mode].cost + arc.cost;
        if (cost < dest.cost)
          dest = {cost, mode, arc};
      }
    };
    relax({i, i + 1, Crossing::Surface, surface(t[i], t[i + 1], rule)}, 0);
    for (unsigned j = i + 4; j <= n && (j - i) * step <= 4000; ++j) {
      if (!landing(t[j].g))
        continue;
      auto arc = structure(t, i, j, step, rule);
      if (std::isfinite(arc.cost))
        relax(arc, arc.kind == Crossing::Tunnel ? 2 : 1);
    }
  }
  auto &last = states[n];
  a.bridgeCost = last[1].cost;
  a.tunnelCost = std::min(last[2].cost, last[3].cost);
  auto best = std::ranges::min_element(last, {}, &Record::cost);
  a.cost = best->cost;
  if (!std::isfinite(a.cost))
    return;
  unsigned state = best - last.begin();
  for (unsigned at = n; at;) {
    auto &s = states[at][state];
    chosen.push_back(s.arc);
    state = s.previous;
    at = s.arc.first;
  }
  std::ranges::reverse(chosen);
}
void build(Alignment &a, const Track &t, const std::vector<Arc> &arcs) {
  a.nodes.push_back({derive(a.id, 840), D(t.front().p, t.front().g.height), 0,
                     t.front().g.height});
  for (auto &arc : arcs) {
    Structure s{};
    s.first = arc.first;
    s.last = arc.last;
    s.kind = arc.kind;
    for (unsigned k = arc.first + 1; k <= arc.last; ++k) {
      D p(t[k].p, elevation(t, arc, k));
      auto prev = a.nodes.back().position;
      a.meters += glm::distance(p, prev);
      s.grade = std::max(s.grade, std::abs(p.z - prev.z) /
                                      glm::distance(Point(p), Point(prev)));
      a.nodes.push_back(
          {derive(a.id, 840, k), p, a.meters, t[k].g.height, arc.kind});
    }
    a.grade = std::max(a.grade, s.grade);
    if (arc.kind == Crossing::Surface)
      continue;
    s.id = derive(derive(a.id, 841, s.first), unsigned(s.kind), s.last);
    s.meters = a.meters - a.nodes[s.first].distance;
    s.cover = arc.cover;
    s.clearance = arc.clearance;
    if (s.kind == Crossing::Tunnel) {
      s.fans = unsigned(std::ceil(s.meters / 250.));
      s.drains = unsigned(std::ceil(s.meters * (1. + arc.leak * .03) / 150.));
      s.exits.push_back(s.first);
      // Exit positions are stationed on the same navigable alignment.
      for (unsigned k = s.first + 1; k < s.last; ++k)
        if (a.nodes[k + 1].distance - a.nodes[s.exits.back()].distance > 250.)
          s.exits.push_back(k);
      s.exits.push_back(s.last);
    } else {
      s.spans = unsigned(std::ceil(s.meters / 150.));
      s.span = s.meters / s.spans;
    }
    a.structures.push_back(std::move(s));
  }
}
} // namespace
Alignment alignHighway(Id id, Point a, Point b, const Survey &sample,
                       Road road) {
  Alignment out;
  out.id = id;
  out.road = road;
  auto rule = highwayRules(road);
  double length = glm::distance(a, b);
  if (!sample || !(length >= 80 && length <= 6000))
    throw std::invalid_argument("invalid alignment survey");
  unsigned n = unsigned(std::ceil(length / 10));
  auto normal = Point(a.y - b.y, b.x - a.x);
  auto trace = [&](double offset) {
    Track t;
    t.reserve(n + 1);
    for (unsigned i = 0; i <= n; ++i) {
      double u = double(i) / n;
      Point p = i == 0 ? a
                : i == n
                    ? b
                    : glm::mix(a, b, u) +
                          normal * (offset * std::sin(std::numbers::pi * u));
      auto g = sample(p);
      if (!(std::isfinite(g.height) && g.stability >= 0 && g.stability <= 1 &&
            g.flood >= 0 && g.flood <= 1 && g.vegetation >= 0 &&
            g.vegetation <= 1 && g.water >= 0 && g.water <= 1 && g.river >= 0 &&
            g.river <= 1 && g.slope >= 0 && std::isfinite(g.slope) &&
            std::isfinite(g.curvature) && std::isfinite(g.groundwater)))
        throw std::invalid_argument("invalid alignment terrain");
      t.push_back({p, g});
    }
    return t;
  };
  auto direct = trace(0.);
  out.cost = out.surfaceCost = out.bridgeCost = out.tunnelCost = inf;
  if (!landing(direct.front().g) || !landing(direct.back().g)) {
    out.failure = "unsafe approach";
    return out;
  }
  std::vector<Arc> winner;
  solve(out, direct, length / n, rule, winner);
  out.surfaceCost = surfaceCost(direct, rule);
  for (double side : {-.12, .12, -.24, .24}) {
    auto alternate = trace(side);
    auto cost = surfaceCost(alternate, rule);
    out.surfaceCost = std::min(out.surfaceCost, cost);
    if (cost < out.cost) {
      out.cost = cost;
      direct = std::move(alternate);
      winner.clear();
      for (unsigned i = 0; i < n; ++i)
        winner.push_back({i, i + 1});
    }
  }
  if (!std::isfinite(out.cost))
    out.failure = "no feasible grade or crossing";
  else
    build(out, direct, winner);
  return out;
}
glm::dvec3 Alignment::at(double distance) const {
  if (nodes.empty() || !(distance >= 0 && distance <= meters))
    throw std::out_of_range("alignment station");
  auto next =
      std::ranges::lower_bound(nodes, distance, {}, &AlignmentNode::distance);
  if (next == nodes.begin() || next->distance == distance)
    return next->position;
  auto &prev = *(next - 1);
  return glm::mix(prev.position, next->position,
                  (distance - prev.distance) /
                      (next->distance - prev.distance));
}
std::span<const AlignmentNode> Alignment::page(unsigned index,
                                               unsigned segments) const {
  if (!segments)
    throw std::invalid_argument("zero alignment page size");
  auto first = size_t(index) * segments;
  if (nodes.empty() || first >= nodes.size() - 1)
    return {};
  return std::span(nodes).subspan(
      first, std::min(nodes.size() - first, size_t(segments) + 1));
}
} // namespace omg::city
