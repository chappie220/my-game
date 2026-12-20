#include "game/runtime/planet_interchange.hpp"

#include "engine/settlement/paving_surface.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <cassert>
#include <format>
#include <tuple>

namespace omg::settlement::walkable {
namespace {
using V = glm::dvec3;
using P = city::Point;
using city::HighwayStation;

struct Arm {
  city::Id street;
  unsigned node, other;
  city::Road road;
  P start, dir;
  double lane;
};

// The surveyed buildings and the seven replacement lots have different
// coordinate frames. Expand each actual oriented footprint by the swept
// half-width and test the complete chord, including its endpoints.
struct Reservation {
  P center, u, v, half;
  bool intersects(P a, P b, double width) const {
    auto local = [&](P q) {
      return P(glm::dot(q - center, u), glm::dot(q - center, v));
    };
    P p = local(a), q = local(b);
    P h = half + width;
    if (glm::any(glm::greaterThan(glm::min(p, q), h)) ||
        glm::any(glm::lessThan(glm::max(p, q), -h)))
      return false;
    P n{p.y - q.y, q.x - p.x};
    return std::abs(glm::dot(n, p)) <= glm::dot(glm::abs(n), h);
  }
};

std::vector<Reservation> foundations(const city::Snapshot &s,
                                     const XiangzhouSite &site) {
  std::vector<Reservation> result;
  for (auto &building : s.buildings) {
    auto &p = building.footprint;
    result.push_back(
        {(p[0] + p[2]) * .5, glm::normalize(p[1] - p[0]),
         glm::normalize(p[3] - p[0]),
         P(glm::distance(p[0], p[1]), glm::distance(p[0], p[3])) * .5});
  }
  for (auto &lot : site.district.parcels) {
    auto b = lot.footprint;
    auto center = site.surveyPoint({(b.x0 + b.x1) * .5, (b.y0 + b.y1) * .5});
    const auto e = site.surveyEast;
    result.push_back({{center.x, center.y},
                      {e.x, e.y},
                      {-e.y, e.x},
                      P(b.x1 - b.x0, b.y1 - b.y0) * .5});
  }
  return result;
}

// Continue a real approach through its last junction. Keep the
// uninterrupted vehicle component containing the playable frontage.
std::vector<Arm> exits(const city::Graph &g, city::Id frontage) {
  auto origin = std::ranges::find(g.edges, frontage, &city::Edge::id);
  assert(origin != g.edges.end());
  std::vector<std::vector<Arm>> arms(g.nodes.size());
  for (auto &e : g.edges) {
    if (e.road == city::Road::Path)
      continue;
    auto &p = e.line;
    const auto lane = city::RoadSection::surveyed(.5 * e.width).lane;
    arms[e.a].push_back({e.id, e.a, e.b, e.road, p.front(),
                         glm::normalize(p.front() - p[1]), lane});
    arms[e.b].push_back({e.id, e.b, e.a, e.road, p.back(),
                         glm::normalize(p.back() - p[p.size() - 2]), lane});
  }
  std::vector<bool> reached(g.nodes.size()), island(g.nodes.size());
  for (const auto &hub : g.intersections)
    island[hub.node] = hub.kind == city::Junction::Roundabout;
  reached[origin->a] = true;
  std::vector<unsigned> open{origin->a};
  std::vector<Arm> out;
  for (unsigned i = 0; i < open.size(); ++i) {
    auto node = open[i];
    for (auto &entry : arms[node]) {
      if (!reached[entry.other]) {
        reached[entry.other] = true;
        open.push_back(entry.other);
      }
    }
    if (island[node])
      continue;
    for (auto &a : arms[node]) {
      if (a.road > city::Road::Collector)
        continue;
      if (std::ranges::none_of(arms[node], [&](auto &b) {
            return glm::dot(a.dir, b.dir) < -.55;
          }))
        out.push_back(a);
    }
  }
  return out;
}

struct Survey {
  const planet::Definition &world;
  const city::Grid &grid;
  planet::Tangent frame;
  std::vector<Reservation> buildings;

  bool intrudes(const HighwayStation &a, const HighwayStation &b) const {
    P x(frame.local(a.position)), y(frame.local(b.position));
    const auto half = std::max(a.halfWidth, b.halfWidth) + .5;
    return std::ranges::any_of(
        buildings, [&](auto &box) { return box.intersects(x, y, half); });
  }
};

// Use an exact straight landing at each end of a cubic transition.
// The longitudinal grade envelope is the intersection of what is
// reachable from the preceding station and from the fixed outer landing.
std::optional<std::vector<HighwayStation>> connector(const Survey &s,
                                                     const Arm &a,
                                                     const HighwayStation &end,
                                                     double sign) {
  auto origin = s.frame.planet(V(a.start, s.grid(a.start).height + .14));
  V lastDirection = sign * end.tangent;

  constexpr double landing = 6.;
  P p = a.start + landing * a.dir;
  V last = end.position - landing * lastDirection;
  P q(s.frame.local(last));
  P dir = glm::normalize(P(glm::transpose(s.frame.axes) * lastDirection));
  double length = glm::distance(p, q);
  if (length < 80. || glm::dot(dir, q - p) < -.3 * length ||
      glm::dot(a.dir, q - p) < -.3 * length)
    return {};

  unsigned count = unsigned(std::ceil(length / 8.));
  std::vector<HighwayStation> ramp(count + 3);
  std::vector<double> arc(ramp.size());
  std::vector<double> height(ramp.size());
  double approach = glm::length(origin) - s.world.radius;
  for (unsigned i = 0; i < ramp.size(); ++i) {
    auto &n = ramp[i];
    if (i == 0 || i >= count + 1) {
      n.position = !i ? origin : i == count + 1 ? last : end.position;
      n.up = glm::normalize(n.position);
      n.terrain =
          !i ? approach - .14 : planet::roadSample(s.world, n.up).height;
      height[i] = glm::length(n.position) - s.world.radius;
    } else {
      double t = double(i - 1) / count, u = 1. - t;
      P x = glm::mix(p, q, t * t * (3. - 2. * t)) +
            length * t * u * (u * a.dir - t * dir);
      if (std::max(std::abs(x.x), std::abs(x.y)) < s.grid.extent()) {
        auto ground = s.grid(x);
        if (ground.water >= .5)
          return {};
        n.position = s.frame.planet(V(x, ground.height + .14));
        n.up = glm::normalize(n.position);
        n.terrain = glm::length(n.position) - s.world.radius - .14;
      } else {
        n.up = glm::normalize(s.frame.planet(V(x, 0.)));
        auto sample = planet::roadSample(s.world, n.up);
        if (sample.ocean())
          return {};
        n.terrain = sample.height;
        n.position = n.up * (s.world.radius + n.terrain + .14);
      }
      height[i] = n.terrain + .14;
    }
    n.halfWidth = std::lerp(a.lane, end.halfWidth,
                            glm::smoothstep(.10, 1., double(i) / std::min(16u, count + 2)));
    if (i) {
      arc[i] = arc[i - 1] +
               planet::arcDistance(ramp[i - 1].up, n.up, s.world.radius);
      if (arc[i] - arc[i - 1] < 1.)
        return {};
      if (s.intrudes(ramp[i - 1], n))
        return {};
    }
  }
  const double limit = .069;
  if (std::abs(approach - height[count + 1]) > limit * arc[count + 1])
    return {};
  for (unsigned i = 1; i <= count; ++i) {
    double rise = limit * (arc[i] - arc[i - 1]);
    double reach = limit * (arc[count + 1] - arc[i]);
    const double target = height[count + 1];
    double z =
        std::clamp(height[i], height[i - 1] - rise, height[i - 1] + rise);
    height[i] = std::clamp(z, target - reach, target + reach);
    ramp[i].position = ramp[i].up * (s.world.radius + height[i]);
  }
  for (unsigned i = 1; i < ramp.size(); ++i) {
    auto &n = ramp[i];
    auto &before = ramp[i - 1];
    double run = arc[i] - arc[i - 1], rise = height[i] - height[i - 1];
    const double scale = 1. + .5 * (height[i] + height[i - 1]) / s.world.radius;
    n.distance = before.distance + std::hypot(run * scale, rise);
    n.grade = rise / run;
    if (std::abs(n.grade) > .07)
      return {};
    n.incoming = height[i] < n.terrain - 8.   ? city::Crossing::Tunnel
                 : height[i] > n.terrain + 3. ? city::Crossing::Viaduct
                                              : city::Crossing::Surface;
    auto chord = glm::normalize(n.position - before.position);
    if (i == 1)
      before.tangent = chord;
    else {
      if (glm::dot(before.tangent, chord) < .96)
        return {};
      before.tangent = glm::normalize(before.tangent + chord);
    }
    n.tangent = chord;
  }
  ramp.back().tangent = lastDirection;
  return ramp;
}
} // namespace

std::vector<HighwayPortal>
connectHighways(const planet::Definition &world,
                const city::ContinentalNetwork &roads, city::Id place,
                const city::Snapshot &s, const XiangzhouSite &site) {
  auto up = s.site.candidates.at(*s.site.chosen).up;
  const Survey survey{world, *s.grid, planet::Tangent::at(up * world.radius),
                      foundations(s, site)};
  auto arms = exits(s.graph, site.surveyRoad);
  const auto center = survey.frame.planet(V(0., 0., survey.grid({}).height));
  const auto local = roads.query(center, 2. * survey.grid.extent());
  std::vector<HighwayPortal> result;
  for (auto index : roads.connections(place)) {
    auto &route = roads.routes[index];
    auto &nodes = route.nodes;
    bool from = roads.towns[route.edge.a].id == place;
    auto other = roads.towns[from ? route.edge.b : route.edge.a].id;
    double sign = from ? 1. : -1.;
    const double limit = nodes.back().distance * .45;
    const double target = std::min(limit, 2.5 * survey.grid.extent());
    auto along = [&](unsigned i) {
      return from ? nodes[i].distance
                  : nodes.back().distance - nodes[i].distance;
    };
    // A survey may move the town away from its coarse planning anchor.
    // Retain only the part of this corridor clear of all actual parcels.
    double requiredTrim = 0.;
    for (auto key : local) {
      const auto &page = roads.pages[key];
      if (page.route != index)
        continue;
      for (unsigned i = page.first + 1; i <= page.last; ++i)
        if (survey.intrudes(nodes[i - 1], nodes[i]))
          requiredTrim = std::max(requiredTrim, along(from ? i : i - 1));
    }
    std::vector<unsigned> joins;
    for (unsigned i = 1; i + 1 < nodes.size(); ++i) {
      unsigned j = from ? i : unsigned(nodes.size() - 1 - i);
      if (along(j) > limit)
        break;
      if (along(j) >= requiredTrim &&
          nodes[j].incoming == city::Crossing::Surface &&
          nodes[j + 1].incoming == city::Crossing::Surface)
        joins.push_back(j);
      if (along(j) >= target * 4. && !joins.empty())
        break;
    }
    std::ranges::sort(joins, {}, [&](unsigned j) {
      return std::pair{std::abs(along(j) - target), j};
    });
    bool joined = false;
    for (unsigned j : joins) {
      const P dest(survey.frame.local(nodes[j].position));
      std::ranges::sort(arms, {}, [&](const Arm &a) {
        auto chord = dest - a.start;
        double align =
            glm::dot(a.dir, chord) / std::max(1., glm::length(chord));
        auto used =
            std::ranges::count(result, a.node, &HighwayPortal::junction);
        double deviation=glm::length(chord)/glm::length(dest);
        return std::tuple{1. - align + .18 * unsigned(a.road) + .40 * used + .65*deviation,
                          a.street, a.node};
      });
      for (auto &a : arms) {
        auto ramp = connector(survey, a, nodes[j], sign);
        if (!ramp)
          continue;
        // Reserve each earlier right of way including its shoulders. A good
        // compass heading alone does not prevent two cubic approaches crossing.
        const bool conflict=std::ranges::any_of(result,[&](const HighwayPortal &other){
          for(auto &x:*ramp) for(auto &y:other.ramp) {
              auto delta=x.position-y.position;
              auto distance=x.halfWidth+y.halfWidth+6.;
              if(glm::dot(delta,delta)<distance*distance) return true;
          }
          return false;
        });
        if(conflict) continue;
        const double meters =
            route.edge.meters - along(j) + ramp->back().distance;
        auto &portal =
            result.emplace_back(route.edge.id, other, a.street, a.node, j, from,
                                std::move(*ramp), route.edge.road, meters);
        auto count = [&](city::Crossing kind) {
          if (kind == city::Crossing::Tunnel)
            ++portal.tunnels;
          else if (kind != city::Crossing::Surface)
            ++portal.bridges;
        };
        for (auto &structure : route.structures)
          if (from ? structure.first >= j : structure.last <= j)
            count(structure.kind);
        for (size_t k = 1; k < portal.ramp.size(); ++k)
          if (portal.ramp[k].incoming != portal.ramp[k - 1].incoming)
            count(portal.ramp[k].incoming);
        joined = true;
        break;
      }
      if (joined)
        break;
    }
    if (!joined)
      throw std::runtime_error(
          std::format("no dry street connection for place {} corridor {}",
                      place, route.edge.id));
  }
  return result;
}
} // namespace omg::settlement::walkable
