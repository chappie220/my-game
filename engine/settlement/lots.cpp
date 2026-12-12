#include "engine/settlement/model.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>

namespace omg::city {
namespace {
double cross(Point a, Point b) { return a.x * b.y - a.y * b.x; }
Point left(Point p) { return {-p.y, p.x}; }
double area(const Polygon &p) {
  double a = 0;
  for (size_t i = 0; i < p.size(); ++i)
    a += cross(p[i], p[(i + 1) % p.size()]);
  return a * .5;
}
Point closest(Point p, Point a, Point b) {
  auto d = b - a;
  return a + d * std::clamp(glm::dot(p - a, d) / glm::dot(d, d), 0., 1.);
}
bool simple(const Polygon &p) {
  for (size_t i = 0; i < p.size(); ++i) {
    Point a = p[i], b = p[(i + 1) % p.size()];
    for (size_t j = i + 2; j < p.size(); ++j) {
      if (!i && j + 1 == p.size())
        continue;
      Point c = p[j], d = p[(j + 1) % p.size()];
      if ((cross(b - a, c - a) * cross(b - a, d - a) < 0 &&
           cross(d - c, a - c) * cross(d - c, b - c) < 0) ||
          glm::distance(a, closest(a, c, d)) < 1e-7 ||
          glm::distance(b, closest(b, c, d)) < 1e-7 ||
          glm::distance(c, closest(c, a, b)) < 1e-7 ||
          glm::distance(d, closest(d, a, b)) < 1e-7)
        return false;
    }
  }
  return true;
}
Zone district(const Layout &layout, Point p) {
  if (layout.districts.empty())
    return Zone::Residential;
  return std::ranges::min_element(
             layout.districts, {},
             [&](auto &d) {
               return std::pair{
                   glm::distance(p, d.center) / std::max(1., d.radius), d.id};
             })
      ->zone;
}
struct Arc {
  unsigned edge;
  bool reverse;
  double angle;
};
} // namespace

Blocks polygonize(const Layout &layout, const Graph &graph) {
  std::vector<std::vector<Arc>> fans(graph.nodes.size());
  std::set<Id> ids;
  for (unsigned i = 0; i < graph.edges.size(); ++i) {
    const Edge &e = graph.edges[i];
    if (e.a == e.b || !ids.insert(e.id).second || e.line.size() < 2 ||
        e.line.front() != graph.nodes.at(e.a).p ||
        e.line.back() != graph.nodes.at(e.b).p ||
        !(e.width > 0 && std::isfinite(e.width)))
      throw std::invalid_argument("invalid road for polygonization");
    for (size_t k = 1; k < e.line.size(); ++k) {
      auto length = glm::distance(e.line[k], e.line[k - 1]);
      if (!(length > 1e-7 && std::isfinite(length)))
        throw std::invalid_argument("degenerate road segment");
    }
    auto angle = [](Point d) { return std::atan2(d.y, d.x); };
    fans[e.a].push_back({i, false, angle(e.line[1] - e.line[0])});
    fans[e.b].push_back(
        {i, true, angle(e.line[e.line.size() - 2] - e.line.back())});
  }
  // Prune cul-de-sacs for face traversal only. Their right of way still
  // excludes development.
  std::vector<unsigned> leaves;
  for (unsigned i = 0; i < fans.size(); ++i)
    if (fans[i].size() == 1)
      leaves.push_back(i);
  while (!leaves.empty()) {
    auto v = leaves.back();
    leaves.pop_back();
    if (fans[v].empty())
      continue;
    auto arc = fans[v].front();
    const auto &e = graph.edges[arc.edge];
    unsigned u = arc.reverse ? e.a : e.b;
    fans[v].clear();
    std::erase_if(fans[u], [&](auto x) { return x.edge == arc.edge; });
    if (fans[u].size() == 1)
      leaves.push_back(u);
  }
  std::vector<Arc> next(2 * graph.edges.size());
  auto slot = [](Arc a) { return 2ULL * a.edge + a.reverse; };
  for (auto &fan : fans) {
    std::ranges::sort(fan, [&](auto a, auto b) {
      return std::pair{a.angle, graph.edges[a.edge].id} <
             std::pair{b.angle, graph.edges[b.edge].id};
    });
    // Clockwise predecessor of the twin keeps a bounded face on the left.
    for (size_t i = 0; i < fan.size(); ++i)
      next[slot(fan[i]) ^ 1] = fan[(i + fan.size() - 1) % fan.size()];
  }
  Blocks result;
  std::vector<bool> visited(next.size());
  for (const auto &fan : fans)
    for (Arc start : fan) {
      if (visited[slot(start)])
        continue;
      std::vector<Arc> edges;
      for (Arc a = start; !visited[slot(a)]; a = next[slot(a)]) {
        visited[slot(a)] = true;
        edges.push_back(a);
      }
      // Canonical cyclic order is independent of node and edge array ordering.
      auto first = std::ranges::min_element(
          edges, {}, [&](Arc a) { return graph.edges[a.edge].id; });
      std::rotate(edges.begin(), first, edges.end());
      Block block{};
      block.id = derive(layout.id, 200);
      for (auto arc : edges) {
        block.edges.push_back(arc.edge);
        const auto &e = graph.edges[arc.edge];
        block.id = derive(block.id, 201, e.id);
        if (!arc.reverse)
          block.boundary.insert(block.boundary.end(), e.line.begin(),
                                e.line.end() - 1);
        else
          block.boundary.insert(block.boundary.end(), e.line.rbegin(),
                                e.line.rend() - 1);
      }
      auto &p = block.boundary;
      block.area = area(p);
      Point center{};
      for (size_t i = 0; i < p.size(); ++i) {
        auto b = p[(i + 1) % p.size()];
        block.perimeter += glm::distance(p[i], b);
        center += (p[i] + b) * cross(p[i], b);
      }
      std::string reason;
      if (block.area < 0)
        reason = "exterior";
      else if (!simple(p))
        reason = "non-simple";
      else if (block.area < 320.)
        reason = "fragment";
      else if (2 * block.area / block.perimeter < 8.)
        reason = "narrow";
      else if (std::ranges::all_of(block.edges, [&](auto i) {
                 return graph.edges[i].road == Road::Highway;
               }))
        reason = "no access";
      if (!reason.empty())
        result.rejected.push_back({std::move(p), reason});
      else {
        block.zone = district(layout, center / (6. * block.area));
        result.blocks.push_back(std::move(block));
      }
    }
  std::ranges::sort(result.blocks, {}, &Block::id);
  return result;
}

namespace {
// Intersect a convex parcel with one inward half-plane. Preserve CCW winding.
void clip(Polygon &p, Point origin, Point inward) {
  if (p.empty())
    return;
  Polygon out;
  Point a = p.back();
  double x = glm::dot(a - origin, inward);
  for (Point b : p) {
    double y = glm::dot(b - origin, inward);
    if ((x < 0) != (y < 0))
      out.push_back(a + (b - a) * (x / (x - y)));
    if (y >= 0)
      out.push_back(b);
    a = b;
    x = y;
  }
  out.erase(
      std::unique(out.begin(), out.end(),
                  [](auto u, auto v) { return glm::distance(u, v) < 1e-6; }),
      out.end());
  if (out.size() > 1 && glm::distance(out.front(), out.back()) < 1e-6)
    out.pop_back();
  p = std::move(out);
}
struct Strip {
  Point a, b;
  unsigned edge;
};
void clearRoad(Polygon &p, Point anchor, Strip s, double clearance) {
  auto q = closest(anchor, s.a, s.b);
  auto d = glm::distance(anchor, q);
  if (d < clearance) {
    p.clear();
    return;
  }
  if (d > clearance + 75)
    return;
  auto n = (anchor - q) / d;
  clip(p, q + n * clearance, n);
}
void clearLot(Polygon &p, Point anchor, const Polygon &other) {
  double best = std::numeric_limits<double>::max();
  Point q{};
  bool inside = true;
  for (size_t k = 0; k < other.size(); ++k) {
    Point a = other[k], b = other[(k + 1) % other.size()];
    inside &= cross(b - a, anchor - a) >= 0;
    auto x = closest(anchor, a, b);
    double d = glm::distance(anchor, x);
    if (d < best) {
      best = d;
      q = x;
    }
  }
  if (!inside && best > .01) {
    // Preserve the full plot if a separating edge already exists. A
    // tangent through the anchor alone can needlessly shave the rear.
    auto apart = [](const Polygon &x, const Polygon &y) {
      for (size_t i = 0; i < x.size(); ++i) {
        auto axis = left(glm::normalize(x[(i + 1) % x.size()] - x[i]));
        if (std::ranges::all_of(
                y, [&](auto v) { return glm::dot(v - x[i], axis) <= 1e-8; }))
          return true;
      }
      return false;
    };
    if (apart(other, p) || apart(p, other))
      return;
  }
  if (inside || best < .01) {
    p.clear();
    return;
  }
  Point n = (anchor - q) / best;
  clip(p, q, n);
}
// Use the actual sight-line facet to bevel the corner. Cutting at the
// nearest vertex along the access normal can discard the entire rear wing.
void clearJunction(Polygon &p, Point anchor, const Polygon &zone) {
  Point n{}, q{};
  double best = -std::numeric_limits<double>::infinity();
  for (size_t i = 0; i < zone.size(); ++i) {
    auto a = zone[i],
         normal = -left(glm::normalize(zone[(i + 1) % zone.size()] - a));
    double offset = glm::dot(anchor - a, normal);
    if (offset > best) {
      best = offset;
      n = normal;
      q = a;
    }
  }
  if (best < .3) {
    p.clear();
    return;
  }
  clip(p, q + .3 * n, n);
}
bool available(Ground g) {
  return std::isfinite(g.height) && g.slope < .17 && g.water < .5 &&
         g.river < .5 && g.flood < .8 && g.stability > .24;
}
struct Frontage {
  double module, depth, setback;
};
Frontage rules(Form form, Zone zone, double intensity) {
  switch (form) {
  case Form::OldTown:
    return {15.5 - 3 * intensity, 22., 1.65};
  case Form::Boulevard:
    return {21. - 4 * intensity, 24., 1.4};
  case Form::Housing:
    return {30. - 6 * intensity, 39., 2.5};
  case Form::Tower:
    return {43. - 6 * intensity, 55., 4.5};
  case Form::Civic:
    return {39., 42., 3.5};
  case Form::Hillside:
  case Form::Waterfront:
    return {28., 25., 3.};
  case Form::Park:
    return {54., 46., 0.};
  case Form::Standard:
    return {zone == Zone::Agricultural ? 31.
            : zone == Zone::Industrial ? 28.
            : zone == Zone::Public     ? 25.
                                       : 18.,
            34.,
            zone == Zone::Industrial   ? 3.5
            : zone == Zone::Commercial ? 2.
                                       : 2.5};
  }
  throw std::invalid_argument("unknown frontage");
}
Zone useFor(Form form, Zone original) {
  switch (form) {
  case Form::OldTown:
    return Zone::Mixed;
  case Form::Boulevard:
    return Zone::Commercial;
  case Form::Civic:
  case Form::Park:
    return Zone::Public;
  case Form::Standard:
    return original;
  default:
    return Zone::Residential;
  }
}

// The actual free interval starts where the envelope clears the frontage,
// not at a constant chainage measured from the centre of an intersection.
double trim(Point origin, Point direction, Point endpoint, const Graph &graph) {
  for (const auto &j : graph.intersections) {
    if (graph.nodes[j.node].p != endpoint)
      continue;
    double extent = 0.;
    for (size_t i = 0; i < j.exclusion.size(); ++i) {
      Point a = j.exclusion[i] - origin,
            b = j.exclusion[(i + 1) % j.exclusion.size()] - origin;
      double x = cross(direction, a), y = cross(direction, b);
      if ((x < 0) != (y < 0))
        extent =
            std::max(extent, glm::dot(glm::mix(a, b, x / (x - y)), direction));
    }
    // Let the end plots extend around the chamfer. The support-plane
    // clip below removes the exact conflict zone before sizing a facade.
    return std::max(extent - 1., j.radius + .3);
  }
  return .5;
}
} // namespace

std::vector<Parcel> subdivide(const Layout &layout, const Graph &source,
                              const Blocks &blocks, const Survey &survey) {
  // Standalone callers may request lots directly from a centreline graph.
  // Use the same junction solver even when no pavement mesh is requested.
  Graph prepared;
  std::vector<unsigned> degree(source.nodes.size());
  for (auto &edge : source.edges) {
    ++degree.at(edge.a);
    ++degree.at(edge.b);
  }
  for (auto &hub : source.intersections)
    if (hub.exclusion.size() >= 3)
      degree.at(hub.node) = 0;
  const bool missing =
      std::ranges::any_of(degree, [](auto n) { return n >= 2; });
  if (missing) {
    prepared = source;
    pave(prepared, survey, [](Point) { return false; });
  }
  const auto &graph = missing ? prepared : source;
  std::vector<Parcel> parcels;
  for (const auto &block : blocks.blocks) {
    auto begin = parcels.size();
    Point low = block.boundary.at(0), high = low;
    for (auto p : block.boundary) {
      low = glm::min(low, p);
      high = glm::max(high, p);
    }
    std::vector<Strip> roadsInBlock, fronts;
    for (unsigned i = 0; i < graph.edges.size(); ++i) {
      const auto &line = graph.edges[i].line;
      auto pad = graph.edges[i].width * .5 + 1.;
      for (size_t k = 1; k < line.size(); ++k) {
        Point a = line[k - 1], b = line[k];
        if (glm::any(glm::lessThan(glm::max(a, b) + pad, low)) ||
            glm::any(glm::greaterThan(glm::min(a, b) - pad, high)))
          continue;
        roadsInBlock.push_back({a, b, i});
      }
    }
    std::ranges::sort(roadsInBlock, [&](const Strip &a, const Strip &b) {
      return std::tuple{graph.edges[a.edge].id, a.a.x, a.a.y} <
             std::tuple{graph.edges[b.edge].id, b.a.x, b.a.y};
    });
    size_t corner = 0;
    for (unsigned i : block.edges) {
      auto &e = graph.edges.at(i);
      for (size_t k = 1; k < e.line.size(); ++k, ++corner) {
        Point a = block.boundary.at(corner),
              b = block.boundary[(corner + 1) % block.boundary.size()];
        if (e.road == Road::Highway)
          continue;
        if (!fronts.empty() && fronts.back().edge == i &&
            glm::dot(glm::normalize(fronts.back().b - fronts.back().a),
                     glm::normalize(b - a)) > .99999)
          fronts.back().b = b;
        else
          fronts.push_back({a, b, i});
      }
    }
    // Reserve the exposed edge for a public garden before fitting private
    // parcels. The best view is downhill on water and uphill on a ridge.
    const bool landscape =
        block.form == Form::Waterfront || block.form == Form::Hillside;
    auto priority = [&](Strip s) {
      auto &edge = graph.edges[s.edge];
      double length = glm::distance(s.a, s.b);
      if (length < 18.)
        return 0.;
      if (landscape) {
        auto g = survey((s.a + s.b) * .5);
        return 5000. +
               (block.form == Form::Waterfront ? -g.height + 5 * g.flood
                                               : g.height) +
               length * .013;
      }
      double alignment =
          std::abs(glm::dot(glm::normalize(s.b - s.a), layout.axis));
      auto retail =
          edge.road <= Road::Collector && block.form != Form::Standard;
      return length * (1. + .42 * alignment) + (retail ? 128. : 0.);
    };
    std::stable_sort(fronts.begin(), fronts.end(),
                     [&](auto a, auto b) { return priority(a) > priority(b); });
    for (size_t i = 0; i < fronts.size(); ++i) {
      auto s = fronts[i];
      auto &edge = graph.edges[s.edge];
      double length = glm::distance(s.a, s.b);
      if (length < 14.)
        continue;
      auto u = (s.b - s.a) / length, v = left(u);
      auto origin = s.a + v * (edge.width * .5 + .6);
      Form form = block.form;
      if (landscape && parcels.size() == begin)
        form = Form::Park;
      else if (!block.plannedZone && form != Form::Standard &&
               form != Form::Park && !landscape &&
               (edge.road == Road::Arterial ||
                (edge.road == Road::Collector &&
                 (form == Form::OldTown || form == Form::Boulevard))))
        form = Form::Boulevard;
      else if (!block.plannedZone && form == Form::Boulevard)
        form = Form::Housing;
      // A planned factory needs a freight-capable frontage of its own.
      if (block.plannedZone && block.zone == Zone::Industrial &&
          (edge.width < 8. ||
           (edge.road != Road::Arterial && edge.road != Road::Collector)))
        continue;
      // Only open space can take its sole access from a pedestrian path.
      if (edge.road == Road::Path && form != Form::Park)
        continue;
      Zone zone = useFor(form, block.zone);
      auto rule = rules(form, zone, block.intensity);
      double start = trim(origin, u, s.a, graph);
      double limit = length - trim(origin + length * u, -u, s.b, graph);
      double usable = limit - start;
      if (usable < 11.)
        continue;
      int count = std::max(1, int(std::round(usable / rule.module)));
      // Short splays consume more of the end bays than a long continuous
      // facade can recover. Avoid throwing away both corners as slivers.
      if (count > 1 && usable / count < 14.)
        --count;
      double step = usable / count;
      auto key = derive(block.id, 202, i);
      double initial = start;
      for (int j = 0; j < count; ++j) {
        Id id = derive(key, 203, j);
        // Give corner plots a wider rear wing where sight splays cut the
        // front. Vary frontage modules within, not across, a street.
        double shift = form == Form::OldTown ? .28 : .21;
        double end =
            j + 1 == count
                ? limit
                : initial +
                      (j + 1. + shift * (double(id % 101) / 100. - .5)) * step;
        Point a = origin + start * u, b = origin + end * u;
        start = end;
        Point anchor = (a + b) * .5;
        // Ray-cast across the face, allocating depth to both opposing rows
        // while leaving a common rear court on large residential blocks.
        double depth = rule.depth;
        for (auto r : roadsInBlock) {
          auto delta = r.b - r.a;
          auto det = cross(v, delta);
          if (std::abs(det) < 1e-8)
            continue;
          auto t = cross(r.a - anchor, delta) / det;
          auto k = cross(r.a - anchor, v) / det;
          if (t > 0 && k >= 0 && k <= 1) {
            auto span = t - graph.edges[r.edge].width * .5 - .6;
            // Stagger opposite rows. The sunnier frontage can use the
            // deep garden, the other keeps a shorter approach. Opposite
            // normals give complementary depth budgets on parallel streets.
            double fraction = .5;
            if (form == Form::Housing || form == Form::Tower ||
                form == Form::Civic)
              fraction += .14 * v.y + .06 * v.x;
            else if (form == Form::OldTown)
              fraction += .10 * v.y;
            depth = std::min(depth, std::max(14., span * fraction));
          }
        }
        if (block.openFrontage)
          depth = std::min(depth,
                           glm::distance(block.boundary[0], block.boundary[3]) -
                               edge.width * .5 - .6);
        Polygon p{a, b, b + v * depth, a + v * depth};
        for (auto road : roadsInBlock) {
          if (p.empty())
            break;
          clearRoad(p, anchor, road, graph.edges[road.edge].width * .5 + .3);
        }
        // Clip the entire parcel, including the approach to the door.
        // A separating support plane also catches edge-only crossings.
        for (auto &hub : graph.intersections) {
          if (p.empty())
            break;
          auto node = graph.nodes.at(hub.node).p;
          auto d = glm::distance(anchor, node);
          if (d > hub.radius + 90.)
            continue;
          clearJunction(p, anchor, hub.exclusion);
        }
        for (auto k = begin; k < parcels.size() && !p.empty(); ++k)
          clearLot(p, anchor, parcels[k].boundary);
        double size = area(p);
        if (size < (form == Form::OldTown ? 105 : 130))
          continue;
        double lo = length, hi = -length;
        for (auto point : p)
          if (std::abs(glm::dot(point - origin, v)) < 1e-6) {
            double t = glm::dot(point - origin, u);
            lo = std::min(lo, t);
            hi = std::max(hi, t);
          }
        if (hi - lo <
            (form == Form::OldTown || form == Form::Boulevard ? 10.1 : 11.))
          continue;
        auto access = origin + u * ((lo + hi) * .5);
        // A narrow end plot carries the lower companion of a tower group.
        Form builtForm = form;
        if (builtForm == Form::Tower && (size < 560 || hi - lo < 25))
          builtForm = Form::Housing;
        double setback = rules(builtForm, zone, block.intensity).setback;
        Polygon buildable = p;
        for (size_t k = 0; k < p.size(); ++k) {
          Point n = left(glm::normalize(p[(k + 1) % p.size()] - p[k]));
          clip(buildable, p[k] + n * setback, n);
        }
        if (area(buildable) < 50 || !available(survey(access)))
          continue;
        Point center{};
        for (Point x : buildable)
          center += x;
        Ground g = survey(center / double(buildable.size()));
        if (form != Form::Park && !available(g))
          continue;
        // Preserve the street as edge zero for entrance and frontage queries.
        auto first = std::ranges::min_element(
            p, {}, [&](Point x) { return glm::distance(x, origin + lo * u); });
        std::rotate(p.begin(), first, p.end());
        if (form == Form::Park)
          buildable.clear();
        parcels.push_back({id, block.id, std::move(p), std::move(buildable),
                           size, hi - lo, setback, s.edge, access, zone, g,
                           builtForm, block.intensity});
      }
    }
  }
  return parcels;
}
} // namespace omg::city
