#include "engine/settlement/traversal.hpp"
#include "engine/environment/world.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/access.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <tuple>
namespace omg::city {
namespace {
struct Prospect {
  unsigned edge, station;
  glm::dvec3 up;
  Point offset;
  double relief;
  Id link;
};
} // namespace
Ground routeGround(const planet::Definition &w, const planet::Tangent &frame,
              Point p) {
  auto n = glm::normalize(frame.planet(glm::dvec3(p, 0.)));
  auto s = planet::sample(w, n);
  Ground g;
  g.height = s.height;
  g.slope = glm::length(glm::cross(n, s.normal)) /
            std::max(.01, glm::dot(n, s.normal));
  g.water = s.water;
  g.vegetation = s.vegetation;
  g.rock = s.rock;
  g.stability =
      std::clamp(1. - .75 * s.sand - .55 * s.ice - .7 * g.slope, 0., 1.);
  g.groundwater =
      std::max(0., std::min(12., s.height - 1.) * (1. - .8 * s.incision));
  g.flood = std::clamp((6. - s.height) / 6., 0., 1.);
  g.river = std::clamp((s.incision - .925) / .075, 0., 1.);
  return g;
}
std::vector<CrossingSite> refineTransport(GlobalPlan &p, unsigned limit) {
  using Clock = std::chrono::steady_clock;
  auto start = Clock::now();
  auto &world = p.config.world;
  auto &edges = p.transport.corridors;
  std::vector<CrossingSite> found;
  std::vector<Prospect> leads;
  // Only survey short sections of the strategic network. Cap the number of
  // planetary probes independently of the number of resident buildings.
  auto access = reservationAccess(p);
  std::map<Id, unsigned> index;
  unsigned count = 0;
  for (unsigned i = 0; i < edges.size(); ++i) {
    auto &e = edges[i];
    e.tunnels = e.bridges = 0;
    index.emplace(e.id, i);
    if (e.road <= Road::Arterial || e.bridge)
      ++count;
  }
  const unsigned step = std::max(1u, (count + 399) / 400);
  for (auto &link : access.links) {
    if (!link.corridor || link.ramp || link.meters < 1200)
      continue;
    auto i = index.at(link.corridor);
    auto &e = edges[i];
    if ((e.road > Road::Arterial && !e.bridge) || e.id % step)
      continue;
    auto a = access.nodes[link.a].up, b = access.nodes[link.b].up;
    auto samples = std::clamp(unsigned(link.meters / 7000.), 2u, 64u);
    for (unsigned j = 1; j < samples; ++j) {
      auto center = glm::normalize(glm::mix(a, b, double(j) / samples));
      auto frame = planet::Tangent::at(center * world.radius);
      auto v = glm::normalize(Point(frame.local(b))) * 320.;
      auto h = routeGround(world, frame, {});
      if (h.height < 8 || h.stability < .32)
        continue;
      auto u = routeGround(world, frame, -v), w = routeGround(world, frame, v);
      if (u.height < 12 || w.height < 12 || std::abs(u.height - w.height) > 24)
        continue;
      auto relief = h.height - .5 * (u.height + w.height);
      if (relief < -9 || relief > 16)
        leads.push_back({i, j, center, v, relief, link.id});
    }
  }
  std::ranges::sort(leads, {}, [&](auto &x) {
    return std::tuple{-std::abs(x.relief), x.link, x.station};
  });
  for (auto &x : leads) {
    if (!limit)
      break;
    auto &e = edges[x.edge];
    auto frame = planet::Tangent::at(x.up * world.radius);
    auto path = alignHighway(
        derive(x.link, 731, x.station), -x.offset, x.offset,
        [&](Point q) { return routeGround(world, frame, q); }, e.road);
    if (!path.failure.empty() || path.structures.empty())
      continue;
    // Tie both landings into a 30 m approach with bounded cut and fill.
    bool supported = true;
    for (bool entry : {true, false}) {
      auto end = entry ? path.nodes.front() : path.nodes.back();
      auto axis = glm::normalize(x.offset) * (entry ? -1. : 1.);
      for (int j = 1; j <= 3; ++j) {
        auto q = Point(end.position) + axis * (10. * j);
        auto g = routeGround(world, frame, q);
        auto from =
            entry ? path.nodes.front().position : path.nodes.back().position;
        double limitRise = e.road == Road::Highway ? .69 : .99;
        double z = std::clamp(g.height, from.z - limitRise, from.z + limitRise);
        if (g.river >= .5 || g.water >= .5 || std::abs(z - g.height) > 5.)
          supported = false;
        glm::dvec3 pos(q, z);
        auto ds = glm::distance(from, pos);
        path.grade = std::max(path.grade, std::abs(from.z - z) / 10.);
        path.meters += ds;
        // Every alternative shares both approaches and their earthworks.
        double approach = ds + 2. * std::abs(z - g.height);
        path.cost += approach;
        path.surfaceCost += approach;
        path.bridgeCost += approach;
        path.tunnelCost += approach;
        AlignmentNode n{derive(end.id, 850, j), pos, entry ? 0. : path.meters,
                        g.height};
        if (entry) {
          for (auto &a : path.nodes)
            a.distance += ds;
          path.nodes.insert(path.nodes.begin(), n);
          for (auto &s : path.structures) {
            ++s.first;
            ++s.last;
            for (auto &k : s.exits)
              ++k;
          }
        } else
          path.nodes.push_back(n);
      }
    }
    if (!supported)
      continue;
    for (auto &s : path.structures)
      if (s.kind == Crossing::Tunnel)
        ++e.tunnels;
      else
        ++e.bridges;
    found.push_back(
        {e.id, p.climate->snapshot->index(x.up), x.up, std::move(path)});
    if (found.size() >= limit)
      break;
  }
  p.ms.structures =
      std::chrono::duration<double, std::milli>(Clock::now() - start).count();
  return found;
}
Config section(const GlobalPlan &plan, const CrossingSite &crossing) {
  auto c = plan.landscape(crossing.region);
  c.settlement = crossing.path.id;
  c.anchor = crossing.up;
  c.rings = 4;
  auto &d = *c.region;
  d.farming = {};
  d.spacing = 80.;
  d.alignment = std::make_shared<Alignment>(crossing.path);
  return c;
}
} // namespace omg::city
