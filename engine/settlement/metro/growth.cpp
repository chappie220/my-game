#include "engine/settlement/metro/farming.hpp"
#include "engine/settlement/metro/stages.hpp"
#include "engine/settlement/traversal.hpp"
#include <algorithm>
#include <numbers>
#include <queue>

namespace omg::city::metro {
namespace {
bool available(const Neighborhood &c) {
  return c.terrain == GroundType::Land && c.pattern != Pattern::Outside;
}
using D = glm::dvec3;
D port(const Neighborhood &c, unsigned edge) {
  auto next = (edge + 1) % 4;
  return {.5 * (c.corners[edge] + c.corners[next]),
          .5 * (c.heights[edge] + c.heights[next])};
}
struct CrossingPair {
  unsigned a, b;
  D start, end;
  double cost;
};
} // namespace
// A river strip is a barrier even when the terrain has two flat banks. Reuse
// the intercity grade/clearance solver with the actual street landing heights.
std::vector<Link> surveyCrossings(const Plan &p) {
  std::vector<CrossingPair> candidates;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (!available(c) || !c.waterfront)
      continue;
    for (unsigned dir : {1u, 2u}) {
      auto k = p.neighbor(i, dir);
      if (k == none || p.cells[k].terrain != GroundType::River)
        continue;
      unsigned width = 0;
      while (k != none && p.cells[k].terrain == GroundType::River &&
             width < 6) {
        k = p.neighbor(k, dir);
        ++width;
      }
      if (k == none || !available(p.cells[k]))
        continue;
      auto a = port(c, dir), b = port(p.cells[k], (dir + 2) % 4);
      double span = glm::distance(a, b);
      if (span > 3000. || std::abs(a.z - b.z) > .055 * span)
        continue;
      double price =
          span + 16 * std::abs(a.z - b.z) + .05 * glm::length(Point(a + b));
      candidates.push_back({i, k, a, b, price});
    }
  }
  std::ranges::sort(candidates, [](auto &a, auto &b) {
    return std::tie(a.cost, a.a, a.b) < std::tie(b.cost, b.a, b.b);
  });
  std::vector<Link> result;
  std::vector<Point> chosen;
  for (auto &x : candidates) {
    auto midpoint = Point(x.start + x.end) * .5;
    if (std::ranges::any_of(chosen, [&](Point q) {
          return glm::distance(q, midpoint) <
                 std::max(1800., glm::distance(x.start, x.end));
        }))
      continue;
    const auto a = Point(x.start), b = Point(x.end);
    auto terrain = [&](Point q) { return routeGround(p.world, p.frame, q); };
    double z0 = x.start.z - terrain(a).height, z1 = x.end.z - terrain(b).height;
    auto path = alignHighway(
        derive(p.cells[x.a].id, 957, p.cells[x.b].id), a, b,
        [&](Point q) {
          auto s = terrain(q);
          // Taper grading back to undisturbed ground over the approach.
          s.height += z0 * std::max(0., 1. - glm::distance(q, a) / 120.) +
                      z1 * std::max(0., 1. - glm::distance(q, b) / 120.);
          return s;
        },
        Road::Arterial);
    if (!path.failure.empty() ||
        !std::ranges::contains(path.structures, Crossing::RiverBridge,
                               &Structure::kind))
      continue;
    auto &l = result.emplace_back(x.a, x.b, Crossing::RiverBridge);
    for (auto &node : path.nodes)
      l.deck.push_back(node.position);
    l.deck.front() = x.start;
    l.deck.back() = x.end;
    chosen.push_back(midpoint);
  }
  return result;
}

namespace {
struct Reach {
  double cost{std::numeric_limits<double>::infinity()};
  unsigned via{none};
  unsigned crossing{none};
};
struct Catchment {
  Plan &p;
  std::vector<Link> bridges;
  std::vector<Reach> reach;
  std::vector<unsigned> order;
  std::vector<bool> road;
  double mainRadius;
  std::vector<double> corridor;

  // Project the actual regional destinations into this chart. These are
  // opportunities for development along trade routes, never roads drawn
  // through the obstacles that the ground survey excluded.
  void approaches(const GlobalPlan &world) {
    if (p.scale < Scale::MediumCity)
      return;
    std::vector<Point> exits;
    for (const auto &link : world.transport.corridors) {
      auto region = p.place.region;
      if (link.a != region && link.b != region)
        continue;
      auto other = link.a == region ? link.b : link.a;
      Point q =
          Point(p.frame.local(world.regions.at(other).up * p.world.radius));
      if (glm::length(q) > 1.)
        exits.push_back(glm::normalize(q));
    }
    for (unsigned i = 0; i < p.cells.size(); ++i) {
      if (!available(p.cells[i]))
        continue;
      auto q = p.cells[i].center - p.cells[p.core].center;
      for (auto dir : exits) {
        auto distance = glm::dot(q, dir);
        if (distance <= 0.)
          continue;
        auto lateral = glm::length(q - distance * dir);
        auto width = std::max(2. * p.pitch, .14 * mainRadius);
        corridor[i] = std::max(corridor[i],
                               glm::smoothstep(.0, .35 * mainRadius, distance) /
                                   (1. + lateral * lateral / (width * width)));
      }
    }
  }

  Catchment(Plan &plan, const GlobalPlan &world, std::vector<Link> candidates)
      : p(plan), bridges(std::move(candidates)), reach(p.cells.size()),
        road(p.cells.size()),
        mainRadius(std::sqrt(p.budget.target * 1.e6 / std::numbers::pi)),
        corridor(p.cells.size()) {
    approaches(world);
    std::vector<std::vector<unsigned>> ports(p.cells.size());
    for (unsigned k = 0; k < bridges.size(); ++k) {
      ports[bridges[k].a].push_back(k);
      ports[bridges[k].b].push_back(k);
    }
    using Step = std::pair<double, unsigned>;
    std::priority_queue<Step, std::vector<Step>, std::greater<>> q;
    reach[p.core].cost = 0.;
    q.emplace(0., p.core);
    double axis = .14 + .21 * p.region.morphology[1] +
                  .12 * p.policy.architecture.coastal;
    while (!q.empty()) {
      auto [cost, i] = q.top();
      q.pop();
      if (cost > reach[i].cost)
        continue;
      order.push_back(i);
      auto &c = p.cells[i];
      auto visit = [&](unsigned j, unsigned k) {
        if (j == none || !available(p.cells[j]))
          return;
        auto &d = p.cells[j];
        bool along = i / p.side == j / p.side;
        double friction = 1. + (along ? -axis : axis) + 4. * d.slope +
                          5. * std::abs(d.elevation - c.elevation) / p.pitch;
        // Flat, well-drained shore terraces attract commercial development.
        // Wet channels have no regular edge, even if both banks are dry.
        if (d.waterfront)
          friction *= 1. - .27 * p.policy.demand.commerce;
        if (p.scale >= Scale::MediumCity) {
          // Compensate for cardinal travel on the street lattice. At the
          // fringe, favor the surveyed regional axes and drier ground.
          auto rel = d.center - p.cells[p.core].center;
          auto delta = glm::abs(
              glm::dvec2{double(int(j % p.side) - int(p.core % p.side)),
                         double(int(j / p.side) - int(p.core / p.side))});
          double taxicab = delta.x + delta.y;
          if (taxicab > 0.)
            friction *= std::lerp(1., glm::length(delta) / taxicab, .62);
          auto fringe =
              glm::smoothstep(.23, .88, glm::length(rel) / mainRadius);
          // A developed approach lowers cumulative costs. At the edge
          // village-sized terraces are easier to serve than a flood basin
          // or an exposed slope with many changes of grade.
          friction *= std::exp(-.78 * corridor[j] +
                               fringe * (.68 * d.incision + .10 * d.soil +
                                         .69 * d.relief - .51 * d.position));
        }
        double next = cost + friction * glm::distance(c.center, d.center);
        if (k != none)
          next += p.pitch * 1.3;
        if (next < reach[j].cost) {
          reach[j] = {next, i, k};
          q.emplace(next, j);
        }
      };
      for (unsigned dir = 0; dir < 4; ++dir)
        visit(p.neighbor(i, dir), none);
      for (auto k : ports[i]) {
        auto &l = bridges[k];
        visit(l.a == i ? l.b : l.a, k);
      }
    }
  }
  void include(unsigned i, Pattern use) {
    auto &c = p.cells[i];
    c.pattern = use;
    c.development = true;
    road[i] = true;
  }
  void add(unsigned i, Function role, double radius) {
    auto &c = p.cells[i];
    p.centers.push_back(
        {derive(c.id, 958, unsigned(role)), role, i, none, radius});
  }
  // Reserve real satellite clusters on reachable sites, far enough outside
  // the compact fabric to leave a rural/green belt. Their routes do not
  // contribute a single intervening cell to the built-up total.
  double satellite(Pattern type, Function role, double desired) {
    unsigned best = none;
    double score = -1.e9;
    for (auto i : order) {
      auto &c = p.cells[i];
      if (c.built() || road[i] || c.slope > .065)
        continue;
      double distance = glm::distance(c.center, p.cells[p.core].center);
      double spacing = distance;
      for (auto &center : p.centers)
        spacing = std::min(
            spacing, glm::distance(c.center, p.cells[center.cell].center));
      if (distance < mainRadius * 1.28 ||
          spacing < std::max(4. * p.pitch, mainRadius * .29))
        continue;
      unsigned clear = 0;
      for (unsigned j = 0; j < 4; ++j) {
        auto k = p.neighbor(i, j);
        clear += k != none && available(p.cells[k]) && !p.cells[k].built();
      }
      if (clear < 4)
        continue;
      bool rural = type == Pattern::Village || type == Pattern::Farm;
      // Separate service areas. A rural community on a bank already
      // served by a nearby village attracts fewer new residents.
      double coverage = 0.;
      if (rural)
        for (auto &center : p.centers) {
          if (center.role != Function::Agriculture &&
              center.role != Function::Village)
            continue;
          auto d =
              glm::distance(c.center, p.cells[center.cell].center) / mainRadius;
          coverage += 1. / (1. + d * d);
        }
      double suit =
          std::min(1., spacing / mainRadius) - .75 * coverage + .35 * c.soil -
          5. * c.slope + .25 * c.waterfront -
          .48 * std::abs(distance / mainRadius - (rural ? 1.84 : 1.55)) -
          .42 * reach[i].cost / mainRadius;
      if (suit > score) {
        score = suit;
        best = i;
      }
    }
    if (best == none)
      return 0.;
    add(best, role, std::sqrt(desired / std::numbers::pi));
    double area = 0.;
    std::queue<unsigned> q;
    q.push(best);
    while (!q.empty() && area < desired) {
      auto i = q.front();
      q.pop();
      auto &c = p.cells[i];
      if (c.built())
        continue;
      bool conflict = false;
      for (unsigned j = 0; j < 4; ++j) {
        auto k = p.neighbor(i, j);
        if (k != none && p.cells[k].built() && p.cells[k].pattern != type)
          conflict = true;
      }
      if (conflict)
        continue;
      include(i, type);
      area += c.area;
      for (unsigned j = 0; j < 4; ++j) {
        auto k = p.neighbor(i, j);
        if (k != none && available(p.cells[k]) && !p.cells[k].built())
          q.push(k);
      }
    }
    for (unsigned k = reach[best].via; k != none; k = reach[k].via)
      road[k] = true;
    return area;
  }
  void publishLinks() {
    for (auto i : order) {
      if (!road[i])
        continue;
      for (unsigned dir : {1u, 2u}) {
        auto j = p.neighbor(i, dir);
        if (j != none && road[j])
          p.links.push_back({i, j});
      }
    }
    for (auto &l : bridges)
      if (road[l.a] && road[l.b])
        p.links.push_back(std::move(l));
  }
};
} // namespace

void grow(Plan &p, const GlobalPlan &world, Options requested,
          std::vector<Link> bridges) {
  Catchment site(p, world, std::move(bridges));
  auto target = p.budget.target * 1.e6;
  auto &order = site.order;
  // A mountain town can trade a low-density fringe for a more compact
  // neighborhood. Only consider ground connected to the actual access point.
  // Keep looking if the resulting market would require an urban high-rise.
  if (!requested.target && p.scale == Scale::Town &&
      p.place.type >= SettlementType::Town) {
    double available = 0.;
    for (auto i : order)
      available += p.cells[i].area;
    // Permit a compact trial up to a gross FAR of one, using the same net
    // residential and office requirements as the capacity ledger. Floor
    // caps, open spaces and industrial employment are checked after fitting.
    double minimum = (32. * p.place.residents + 24. * p.place.jobs) / .67;
    if (available < target && .91 * available >= minimum) {
      target = .91 * available;
      if (!requested.development)
        p.budget.development = available * 1.e-6;
      p.budget.target = target * 1.e-6;
      site.mainRadius = std::sqrt(target / std::numbers::pi);
    }
  }
  site.add(p.core, Function::Core, site.mainRadius * .53);
  double housing = 0.;
  bool large = target >= 50.e6 && order.size() > 64;
  double fringe = large ? std::min(target * .041, 26.e6) : 0.;
  unsigned next = 0;
  auto extend = [&](double end) {
    while (housing < end && next < order.size()) {
      auto i = order[next++];
      if (p.cells[i].built())
        continue;
      site.include(i, Pattern::Urban);
      housing += p.cells[i].area;
    }
  };
  // Each outlying settlement must use whole neighborhoods. Keep enough
  // slack for rounding, then return the balance to the compact urban edge.
  unsigned extra = additionalMarkets(p);
  extend(target - fringe -
         p.pitch * p.pitch * ((large ? 9. : 0.) + 1.35 * extra));
  if (large) {
    unsigned satellites = p.scale == Scale::Metropolis ? 3 : 1;
    for (unsigned i = 0; i < satellites; i++)
      housing += site.satellite(Pattern::Satellite, Function::Satellite,
                                fringe * .6 / satellites);
    housing += site.satellite(Pattern::IndustrialPark, Function::Industry,
                              fringe * .125);
    housing += site.satellite(Pattern::LogisticsHub, Function::Logistics,
                              fringe * .09);
    for (unsigned i = 0; i < 3; ++i)
      housing +=
          site.satellite(Pattern::Village, Function::Village, fringe * .04);
  }
  unsigned markets = extra + (large && p.farmBudget > 0.);
  if (markets && next < order.size()) {
    // Hold the next stretch of the urban frontier free of rural seeds.
    // A market only uses urban acreage for its actual housing and yards.
    auto begin = std::min(order.size(), size_t(next + 16 + 2 * extra));
    auto rural =
        marketSites(p, std::span(order).subspan(begin), site.road, markets);
    if (large && rural.empty())
      housing +=
          site.satellite(Pattern::Farm, Function::Agriculture, fringe * .02);
    for (auto i : rural) {
      auto &c = p.cells[i];
      if (housing + c.area > target)
        continue;
      site.add(i, Function::Agriculture, std::sqrt(c.area / std::numbers::pi));
      site.include(i, Pattern::Farm);
      housing += c.area;
      for (unsigned j = site.reach[i].via; j != none; j = site.reach[j].via)
        site.road[j] = true;
    }
  }
  extend(target);
  if (housing < target)
    throw LandShortfall(
        "insufficient connected buildable terrain for metropolitan target");
  // Whole neighborhoods can overshoot the target. A caller-supplied
  // development limit also applies to the last occupied neighborhood.
  if (requested.development && housing > requested.development * 1.e6 + 1.e-4)
    throw std::invalid_argument(
        "whole neighborhoods exceed the development limit");
  site.publishLinks();

  // Allocate reserve land from existing approaches and settlement edges.
  // High-quality soils, tidal margins and drainage corridors can extend
  // inward between the serviced axes instead of forming a uniform ring.
  using Step = std::pair<double, unsigned>;
  std::priority_queue<Step, std::vector<Step>, std::greater<>> reserve;
  std::vector<double> costToServe(p.cells.size(),
                                  std::numeric_limits<double>::infinity());
  for (auto i : order)
    if (p.cells[i].built()) {
      costToServe[i] = 0.;
      reserve.emplace(0., i);
    }
  double development = housing;
  while (!reserve.empty()) {
    auto [cost, i] = reserve.top();
    reserve.pop();
    if (cost != costToServe[i])
      continue;
    auto &c = p.cells[i];
    if (!c.development) {
      if (development + c.area > p.budget.development * 1.e6)
        break;
      c.development = true;
      development += c.area;
    }
    for (unsigned dir = 0; dir < 4; ++dir) {
      auto k = p.neighbor(i, dir);
      if (k == none || !available(p.cells[k]) || p.cells[k].development)
        continue;
      auto &other = p.cells[k];
      // Preserve productive flood plains between the axes. A village road
      // can lower transport costs, but does not make its whole length a
      // strip of future urban land.
      double terrace =
          p.scale >= Scale::SmallCity
              ? glm::smoothstep(-.56, .62, double(other.position))
              : glm::smoothstep(-12., 16.,
                                other.elevation - p.region.features.elevation);
      double soil =
          other.soil * (1. - glm::smoothstep(.006, .025, other.slope));
      double priority = std::max(site.corridor[k], .69 * site.road[k]);
      double constraint = 18. * other.slope + 4. * other.incision +
                          2.4 * other.waterfront + 1.3 * other.relief +
                          soil * (1.3 + 4.5 * (1. - terrace));
      double step = glm::distance(other.center, c.center);
      double candidate = cost + step * (1. + constraint) * (1. - .8 * priority);
      if (c.built())
        candidate +=
            p.pitch * (1. - priority) *
            (8. * (1. - terrace) + 8. * soil +
             (c.pattern == Pattern::Village || c.pattern == Pattern::Farm
                  ? 6.
                  : 0.));
      if (candidate < costToServe[k]) {
        costToServe[k] = candidate;
        reserve.emplace(candidate, k);
      }
    }
  }
  for (auto i : order) {
    auto &c = p.cells[i];
    if (!c.development)
      continue;
    for (unsigned dir = 0; dir < 4; ++dir) {
      auto k = p.neighbor(i, dir);
      if (k == none || !p.cells[k].development)
        p.developmentBoundary.push_back(
            {c.corners[dir], c.corners[(dir + 1) % 4]});
    }
  }
  cultivate(p);
  woodland(p);
}
} // namespace omg::city::metro
