#include "engine/settlement/roads.hpp"
#include "engine/settlement/road_design.hpp"

#include <algorithm>
#include <array>
#include <queue>
#include <tuple>

namespace omg::city {
namespace {
struct Rule {
  double width, grade, speed;
};
Rule rule(Road kind, bool urban = false) {
  switch (kind) {
  case Road::Highway:
    return {14, .07, 25};
  case Road::Arterial:
    return {urban ? 12. : 11., .10, 14};
  case Road::Collector:
    return {urban ? 10. : 9.5, .11, 11};
  case Road::Local:
    return {8, .12, 8};
  case Road::Service:
    return {6, .14, 5};
  case Road::Path:
    return {3, .09, 0};
  }
  throw std::invalid_argument("unknown road class");
}
Point left(Point p) { return {-p.y, p.x}; }
constexpr double inf = std::numeric_limits<double>::infinity();
bool allowed(const Ground &g) {
  return g.water < .5 && g.river < .5 && g.flood < .8 && g.slope < .22 &&
         std::isfinite(g.height);
}
// Validate the complete reservation, including both shoulders.
double cost(Point a, Point b, Rule r, const Survey &sample) {
  double distance = glm::length(b - a);
  auto normal = left(b - a) / distance;
  int n = int(std::ceil(distance / 1.5));
  double previous = 0, sum = 0;
  for (int j = 0; j <= n; ++j) {
    Point p = glm::mix(a, b, double(j) / n);
    auto g = sample(p);
    double grade = j ? std::abs(g.height - previous) * n / distance : 0.;
    if (!allowed(g) || grade > r.grade)
      return inf;
    previous = g.height;
    for (double offset : {-.5, -.25, .25, .5}) {
      auto side = sample(p + normal * (offset * r.width));
      if (!allowed(side) ||
          std::abs(side.height - g.height) > .18 * std::abs(offset) * r.width)
        return inf;
    }
    sum += 40 * grade * grade + 3 * g.flood + 4 * g.river + .8 * g.slope +
           2 * std::abs(g.curvature) + .2 * (1 - g.stability);
  }
  return distance * (1 + std::max(0., sum / (n + 1)));
}

// A* on transverse gates. A route advances through each gate exactly once;
// lateral motion is bounded to keep the road within its own corridor.
Polygon trace(Point a, Point b, bool preferDirect, Rule r, const Survey &sample,
              unsigned &expanded) {
  if (preferDirect && std::isfinite(cost(a, b, r, sample)))
    return {a, b};
  // Reserve room for the shared intersection chord and outer miter before
  // the first bend. Short streets have fewer opportunities to deviate.
  constexpr int mid = 2, lanes = 5;
  const int gates = std::clamp(int(glm::distance(a, b) / 16.), 1, 4);
  const int finish = gates * lanes + mid;
  auto offset = left(b - a) * .06;
  auto position = [&](int i) {
    return glm::mix(a, b, double(i / lanes) / gates) +
           offset * double(i % lanes - mid);
  };
  using Entry = std::tuple<double, int, double>;
  std::priority_queue<Entry, std::vector<Entry>, std::greater<>> queue;
  std::array<double, 5 * lanes> best;
  std::array<int, 5 * lanes> previous;
  best.fill(inf);
  best[mid] = 0;
  queue.emplace(glm::length(b - a), mid, 0.);
  while (!queue.empty()) {
    auto [estimate, i, g] = queue.top();
    queue.pop();
    if (g > best[i])
      continue;
    ++expanded;
    if (i == finish) {
      Polygon line{b};
      int last = finish;
      while (i != mid) {
        int j = previous[i];
        if (i != finish && last - i != i - j)
          line.push_back(position(i));
        last = i;
        i = j;
      }
      line.push_back(a);
      std::reverse(line.begin(), line.end());
      // Re-check signed path segments after collinear point removal.
      for (size_t k = 1; k < line.size(); ++k)
        if (!std::isfinite(cost(line[k - 1], line[k], r, sample)))
          return {};
      return line;
    }
    for (int delta : {0, -1, 1}) {
      int j = i + lanes + delta;
      if (j / lanes != i / lanes + 1 ||
          std::abs(j % lanes - mid) > gates - j / lanes)
        continue;
      double next = g + cost(position(i), position(j), r, sample) +
                    (delta ? .025 * glm::length(b - a) : 0.);
      if (next < best[j]) {
        best[j] = next;
        previous[j] = i;
        queue.emplace(next + glm::length(position(j) - b), j, next);
      }
    }
  }
  return {};
}

using Adj = std::vector<std::vector<std::pair<unsigned, unsigned>>>;
Adj links(const Graph &graph) {
  Adj result(graph.nodes.size());
  for (unsigned i = 0; i < graph.edges.size(); ++i) {
    auto &e = graph.edges[i];
    result.at(e.a).emplace_back(e.b, i);
    result.at(e.b).emplace_back(e.a, i);
  }
  return result;
}
void retainCore(Graph &g, unsigned root) {
  auto adjacency = links(g);
  std::vector<unsigned> remap(g.nodes.size(), ~0u), pending{root};
  std::vector<Node> nodes;
  // Publish only streets reachable from the chosen centre.
  for (size_t k = 0; k < pending.size(); ++k) {
    auto i = pending[k];
    if (remap[i] != ~0u)
      continue;
    remap[i] = unsigned(nodes.size());
    nodes.push_back(g.nodes[i]);
    for (auto [j, e] : adjacency[i])
      pending.push_back(j);
  }
  std::erase_if(g.edges, [&](Edge &e) {
    e.a = remap[e.a];
    e.b = remap[e.b];
    return e.a == ~0u;
  });
  g.nodes = std::move(nodes);
  if (g.edges.empty())
    g.nodes.clear();
}
// A traced route can leave its nominal corridor, notably on diagonal links.
// Never publish an unmodelled crossing or overlap with a separate street.
bool conflict(const Graph &g, unsigned a, unsigned b, const Polygon &line,
              double width) {
  auto near = [](Point p, Point start, Point end, double pad) {
    Point u = end - start;
    return glm::distance(p,
                         start + u * std::clamp(glm::dot(p - start, u) / glm::dot(u, u),
                                            0., 1.)) < pad;
  };
  for (auto &e : g.edges) {
    if (a == e.a || a == e.b || b == e.a || b == e.b)
      continue;
    double pad = .5 * (width + e.width) + 1;
    for (size_t i = 1; i < line.size(); ++i) {
      Point p = line[i - 1], q = line[i];
      for (size_t j = 1; j < e.line.size(); ++j) {
        Point r = e.line[j - 1], s = e.line[j];
        if (glm::any(glm::lessThan(glm::max(p, q) + pad, glm::min(r, s))) ||
            glm::any(glm::lessThan(glm::max(r, s) + pad, glm::min(p, q))))
          continue;
        auto u = left(q - p), v = left(s - r);
        if ((glm::dot(u, r - p) * glm::dot(u, s - p) < 0 &&
             glm::dot(v, p - r) * glm::dot(v, q - r) < 0) ||
            near(p, r, s, pad) || near(q, r, s, pad) || near(r, p, q, pad) ||
            near(s, p, q, pad))
          return true;
      }
    }
  }
  return false;
}
struct Link {
  unsigned a, b;
  Road kind;
  double width{};
};

// Reserve the whole straight run before terrain and parcel checks. A
// long shopping block needs room for parking and a clear pedestrian lane
// on both sides, including the opposite arm of every through junction.
void reserveRuns(std::vector<Link> &plan, const Graph &g, bool urban) {
  std::vector<std::vector<size_t>> incident(g.nodes.size());
  for (size_t i = 0; i < plan.size(); ++i) {
    auto &link = plan[i];
    if (link.kind == Road::Path) {
      link.width = rule(link.kind).width;
      continue;
    }
    incident[link.a].push_back(i);
    incident[link.b].push_back(i);
  }
  for (size_t i = 0; i < plan.size(); ++i) {
    if (plan[i].width) continue;
    std::vector<size_t> run{i};
    double width = 0.;
    plan[i].width = rule(plan[i].kind, urban).width;
    for (size_t k = 0; k < run.size(); ++k) {
      const auto &link = plan[run[k]];
      const auto delta = g.nodes[link.b].p - g.nodes[link.a].p;
      width = std::max(width, link.width);
      if (urban && link.kind <= Road::Local && glm::length(delta) >= 100.)
        width = std::max(width, frontageWidth);
      for (unsigned node : {link.a, link.b})
        for (auto j : incident[node]) {
          auto &next = plan[j];
          if (next.width) continue;
          auto other = g.nodes[next.b].p - g.nodes[next.a].p;
          if (std::abs(glm::dot(left(delta), other)) > 1.e-7) continue;
          next.width = rule(next.kind, urban).width;
          run.push_back(j);
        }
    }
    for (auto j : run) plan[j].width = width;
  }
}

// Grow a small number of collector-bounded districts. Each district chooses
// its own infill depth, orientation and split positions. Split lines stop at
// the parent perimeter, so a short lane never forces a city-wide through road.
std::vector<Link> urbanPlan(const Layout &layout, const Graph &g, int nx,
                            int ny) {
  std::vector<Link> plan;
  auto index = [&](int i, int j) {
    return unsigned((j + ny) * (2 * nx + 1) + i + nx);
  };
  auto trim = [&](int i, int j) {
    // Chamfer peripheral corners; don't force a rectangular ring.
    Id key = derive(layout.id, 104, (i > 0) + 2 * (j > 0));
    return std::min(std::min(nx, ny) - 1, 1 + int(key % 2));
  };
  auto inside = [&](int i, int j) {
    return std::abs(i) + std::abs(j) <= nx + ny - trim(i, j);
  };
  auto row = [&](int i, int x, int j, Road r) {
    for (; i < x; ++i)
      if (inside(i, j) && inside(i + 1, j))
        plan.push_back({index(i, j), index(i + 1, j), r});
  };
  auto column = [&](int i, int j, int y, Road r) {
    for (; j < y; ++j)
      if (inside(i, j) && inside(i, j + 1))
        plan.push_back({index(i, j), index(i, j + 1), r});
  };
  row(-nx, nx, 0, Road::Arterial);
  column(0, -ny, ny, Road::Collector);
  for (int sign : {-1, 1}) {
    row(-nx, nx, sign * ny, sign < 0 ? Road::Collector : Road::Local);
    column(sign * nx, -ny, ny, Road::Local);
    for (int flank : {-1, 1}) {
      int n = trim(sign, flank);
      for (int k = 0; k < n; ++k)
        plan.push_back(
            {index(sign * (nx - k), flank * (ny - n + k)),
             index(sign * (nx - k - 1), flank * (ny - n + k + 1)),
             sign > 0 && flank > 0 && k == 0 ? Road::Path : Road::Local});
    }
  }
  auto split = [&](this auto &&self, int a, int b, int c, int d) -> void {
    auto key = derive(g.nodes[index(a, b)].id, 105, g.nodes[index(c, d)].id);
    double w = glm::distance(g.nodes[index(a, b)].p, g.nodes[index(c, b)].p);
    double h = glm::distance(g.nodes[index(a, b)].p, g.nodes[index(a, d)].p);
    Point center = (g.nodes[index(a, b)].p + g.nodes[index(c, d)].p) * .5;
    auto owner = std::ranges::min_element(layout.districts, {}, [&](auto &z) {
      return std::pair{glm::distance(z.center, center) / std::max(1., z.radius),
                       z.id};
    });
    auto zone =
        owner == layout.districts.end() ? Zone::Residential : owner->zone;
    // Mixed old fabric keeps fine-grained service alleys. Larger residential
    // compounds share a single access street and keep their interior court.
    bool old = zone == Zone::Mixed;
    double target = old                         ? 78
                    : zone == Zone::Commercial  ? 119
                    : zone == Zone::Residential ? 148
                                                : 135;
    bool court =
        zone == Zone::Residential && w * h > 11300 && std::max(w, h) < target;
    if (court)
      target = 100;
    if (c - a < 2 || w < target)
      w = 0;
    if (d - b < 2 || h < target)
      h = 0;
    if (!w && !h)
      return;
    bool across = w > h * (.83 + .0034 * (key % 101));
    int n = across ? c - a : d - b;
    int offset = n / 2 + (n % 2 && (key & 128));
    if (n == 4 && ((key >> 8) % 3 == 0))
      offset = (key & 2) ? 3 : 1;
    Road kind = std::max(w, h) > 219              ? Road::Collector
                : old || zone == Zone::Industrial ? Road::Service
                                                  : Road::Local;
    if (kind == Road::Local && zone == Zone::Public && !across && c - a <= 2)
      kind = Road::Path;
    if (court)
      kind =
          (key & 2) && std::min(c - a, d - b) == 1 ? Road::Path : Road::Service;
    if (across) {
      column(a + offset, b, d, kind);
      self(a, b, a + offset, d);
      self(a + offset, b, c, d);
    } else {
      row(a, c, b + offset, kind);
      self(a, b, c, b + offset);
      self(a, b + offset, c, d);
    }
  };
  for (int a : {-nx, 0})
    for (int b : {-ny, 0})
      split(a, b, a + nx, b + ny);

  // Remove unused split anchors along continuous links. A through street
  // without a connecting arm should not acquire zebra crossings or setbacks.
  std::vector<unsigned> degree(g.nodes.size());
  std::vector<size_t> outgoing(g.nodes.size());
  for (size_t k = 0; k < plan.size(); ++k) {
    ++degree[plan[k].a];
    ++degree[plan[k].b];
    outgoing[plan[k].a] = k;
  }
  for (auto &p : plan) {
    while (degree[p.b] == 2) {
      auto &next = plan[outgoing[p.b]];
      if (next.a == next.b || next.a != p.b || p.kind != next.kind ||
          p.a == next.b)
        break;
      auto u = g.nodes[p.b].p - g.nodes[p.a].p;
      auto v = g.nodes[next.b].p - g.nodes[p.b].p;
      if (glm::length(u + v) > 148 ||
          glm::dot(glm::normalize(u), glm::normalize(v)) < .94)
        break;
      p.b = next.b;
      next.a = next.b;
    }
  }
  std::erase_if(plan, [](auto &p) { return p.a == p.b; });
  std::stable_sort(plan.begin(), plan.end(),
                   [](auto &a, auto &b) { return a.kind < b.kind; });
  return plan;
}
} // namespace

static Graph grow(const Layout &layout, const Survey &sample, bool adapt) {
  if (!(layout.rings >= 1 && layout.rings <= 16 && layout.spacing >= 50 &&
        layout.spacing <= 120 && layout.aspect >= 1 && layout.aspect <= 2 &&
        std::abs(glm::length(layout.axis) - 1) < 1e-6))
    throw std::invalid_argument("unsupported road layout");
  Graph g;
  int ny = int(layout.rings), nx = int(std::round(ny * layout.aspect));
  auto index = [&](int i, int j) {
    return unsigned((j + ny) * (2 * nx + 1) + i + nx);
  };
  auto axis = layout.axis, side = left(axis);
  const bool urban =
      ny >= 2 && (layout.kind == Kind::Urban || layout.kind == Kind::Town);
  const bool rural = layout.kind == Kind::Farm || layout.kind == Kind::Village;
  const bool winding =
      rural || layout.kind == Kind::Mountain || layout.kind == Kind::Coastal;
  // Coastlines bend toward the drier flank. Farms keep an uninterrupted
  // field on the more fertile side of the principal corridor.
  auto flank = [&](double sign) {
    return sample(side * (layout.spacing * .8 * sign));
  };
  auto north = flank(1), south = flank(-1);
  double inland =
      north.height - 8 * north.flood > south.height - 8 * south.flood ? 1.
                                                                      : -1.;
  int field = north.soil - north.flood > south.soil - south.flood ? 0 : -1;
  for (int j = -ny; j <= ny; ++j)
    for (int i = -nx; i <= nx; ++i) {
      Id id = derive(layout.id, 100, Id((j + 32) * 128 + i + 64));
      auto jitter = [&](int n) {
        return double(derive(id, 101, n) >> 11) * 0x1p-52 - 1.;
      };
      double x = i * (ny * layout.aspect / nx), y = j;
      Point p = axis * x + side * y;
      if (urban) {
        // Vary block spacing once per grid line. All nodes on that line
        // retain the same lateral coordinate, including infill T junctions.
        auto spacing = [&](int line, int count, Id domain) {
          if (!line || std::abs(line) == count) return 0.;
          return .14 * (double(derive(layout.id, domain, line + 32) >> 11) * 0x1p-52 - 1.);
        };
        p += axis * spacing(i, nx, 106) + side * spacing(j, ny, 107);
      } else if (winding && (i || j)) {
        p += side * (.16 * std::sin(x * 1.7)) +
             axis * (.09 * std::sin(y * 1.9));
        p += .077 * (axis * jitter(0) + side * jitter(1));
      }
      if (adapt && layout.kind == Kind::Coastal) {
        double fraction = double(i) / nx;
        p += side * (inland * .19 * fraction * fraction -
                     .14 * y * std::abs(fraction));
      }
      p *= layout.spacing;
      Point chosen = p;
      double best = inf;
      if ((i || j) && (winding || !allowed(sample(p))))
        for (Point direction : {Point{}, axis, side, -axis, -side}) {
          Point q = p + .063 * layout.spacing * direction;
          auto t = sample(q);
          double score = t.slope + .4 * t.flood + .6 * t.river +
                         std::abs(t.curvature) + .012 * glm::length(direction);
          if (allowed(t) && score < best) {
            best = score;
            chosen = q;
          }
        }
      g.nodes.push_back({id, chosen});
    }
  // Street hierarchy precedes local infill. All crossings are shared anchors.
  // Reject branches too acute for a common hub before they enter topology.
  // The cut radius is bounded by 14 m, leaving 2 m for the first bend.
  std::vector<std::vector<std::pair<Point, double>>> entries(g.nodes.size());
  auto fits = [&](unsigned node, Point direction, double width) {
    for (auto [other, w] : entries[node]) {
      double angle = 2. * std::asin(.5 * std::max(width, w) / (14. - 1.6));
      if (glm::dot(direction, other) > std::cos(angle))
        return false;
    }
    return true;
  };
  auto connect = [&](unsigned a, unsigned b, Road kind, double width) {
    if (std::ranges::any_of(g.edges, [&](auto &e) {
          return (e.a == a && e.b == b) || (e.a == b && e.b == a);
        }))
      return;
    if (glm::distance(g.nodes[a].p, g.nodes[b].p) < 29)
      return;
    Rule r = rule(kind, urban);
    r.width = width;
    auto line = trace(g.nodes[a].p, g.nodes[b].p, !winding || kind > Road::Collector,
                      r, sample, g.expanded);
    if (line.empty())
      return;
    auto start = glm::normalize(line[1] - line.front());
    auto end = glm::normalize(line[line.size() - 2] - line.back());
    if (!fits(a, start, r.width) || !fits(b, end, r.width)) {
      start = glm::normalize(line.back() - line.front());
      end = -start;
      if (line.size() == 2 || !fits(a, start, r.width) ||
          !fits(b, end, r.width) ||
          !std::isfinite(cost(line.front(), line.back(), r, sample)))
        return;
      line = {g.nodes[a].p, g.nodes[b].p};
    }
    if (urban && conflict(g, a, b, line, r.width))
      return;
    entries[a].emplace_back(start, r.width);
    entries[b].emplace_back(end, r.width);
    g.edges.push_back({derive(g.nodes[a].id, 102, g.nodes[b].id), a, b, kind,
                       r.width, r.grade, std::move(line)});
  };
  if (urban) {
    auto plan = urbanPlan(layout, g, nx, ny);
    reserveRuns(plan, g, true);
    for (auto &link : plan) {
      // Paths may shorten a walk, but cannot become the sole connection
      // for emergency vehicles. All motor streets are already committed.
      if (link.kind == Road::Path &&
          !std::isfinite(navigate(g, link.a, link.b, Mode::Vehicle).seconds))
        continue;
      connect(link.a, link.b, link.kind, link.width);
    }
    // The street fan can leave an oversized superblock when an approach
    // was rejected. Connect existing boundary nodes across the interior
    // once, favouring a short route close to the middle of the face.
    auto faces = polygonize(layout, g);
    for (const auto &face : faces.blocks) {
      if (face.area < 14500.)
        continue;
      Point middle{};
      for (auto p : face.boundary)
        middle += p / double(face.boundary.size());
      std::vector<std::tuple<double, unsigned, unsigned>> chords;
      for (auto i : face.edges)
        for (auto j : face.edges) {
          auto &e = g.edges[i], &f = g.edges[j];
          for (auto a : {e.a, e.b})
            for (auto b : {f.a, f.b}) {
              if (a >= b)
                continue;
              auto u = g.nodes[a].p, v = g.nodes[b].p;
              auto mid = (u + v) * .5;
              double d = glm::distance(mid, middle), len = glm::distance(u, v);
              if (d > .24 * std::sqrt(face.area) || len > 160. || len < 63.)
                continue;
              // Odd-even containment plus conflict() excludes chords outside
              // concave faces and links that would cross existing streets.
              bool within = false;
              auto p = face.boundary.back();
              for (auto q : face.boundary) {
                if ((p.y < mid.y) != (q.y < mid.y) &&
                    mid.x < p.x + (q.x - p.x) * (mid.y - p.y) / (q.y - p.y))
                  within = !within;
                p = q;
              }
              if (within)
                chords.emplace_back(d * 1.65 + len, a, b);
            }
        }
      std::ranges::sort(chords);
      auto end = std::ranges::unique(chords);
      chords.erase(end.begin(), end.end());
      for (auto [score, a, b] : chords) {
        auto before = g.edges.size();
        double width = rule(Road::Service).width;
        const auto dir = glm::normalize(g.nodes[b].p - g.nodes[a].p);
        for (auto node : {a, b})
          for (auto [other, w] : entries[node])
            if (std::abs(glm::dot(left(dir), other)) < 1.e-8)
              width = std::max(width, w);
        connect(a, b, Road::Service, width);
        if (g.edges.size() != before)
          break;
      }
    }
    auto root = index(0, 0);
    // A small channel or depression at the survey origin can isolate it
    // from all approaches. Use the closest accessible block corner within
    // this survey, keeping its entire connected component and no others.
    if (entries[root].empty()) {
      double best = inf;
      for (auto &face : faces.blocks)
        for (auto i : face.edges)
          for (auto node : {g.edges[i].a, g.edges[i].b}) {
            double distance = glm::length(g.nodes[node].p);
            if (distance < best) {
              best = distance;
              root = node;
            }
          }
    }
    retainCore(g, root);
    return g;
  }
  std::vector<Link> plan;
  for (int i = -nx; i < nx; ++i)
    plan.push_back({index(i, 0), index(i + 1, 0), Road::Arterial});
  for (int i = -nx; i <= nx; ++i)
    for (int j = -ny; j < ny; ++j) {
      if (adapt && layout.kind == Kind::Farm && i == 0 && j == field)
        continue;
      if (winding && ny >= 2 && i && std::abs(i) != nx &&
          (i + 2 * j + 64) % 5 == 0)
        continue;
      Road kind = i == 0                 ? Road::Collector
                  : i == -nx && j == -ny ? Road::Service
                                         : Road::Local;
      plan.push_back({index(i, j), index(i, j + 1), kind});
    }
  for (int j = -ny; j <= ny; ++j)
    if (j)
      for (int i = -nx; i < nx; ++i) {
        Road kind = Road::Local;
        if (j == ny && i == nx - 1)
          kind = Road::Path;
        else if (j == -ny && layout.kind == Kind::Urban)
          kind = Road::Highway;
        else if (j == -ny && (rural || layout.kind == Kind::Industrial))
          kind = Road::Service;
        else if (j % 3 == 0)
          kind = Road::Collector;
        for (auto &d : layout.districts)
          if (kind == Road::Local && d.zone == Zone::Industrial &&
              glm::distance(d.center, g.nodes[index(i, j)].p) < d.radius)
            kind = Road::Service;
        plan.push_back({index(i, j), index(i + 1, j), kind});
      }
  reserveRuns(plan, g, false);
  for (auto &link : plan) connect(link.a, link.b, link.kind, link.width);
  retainCore(g, index(0, 0));
  return g;
}

Graph roads(const Layout &layout, const Survey &sample) {
  auto graph = grow(layout, sample, true);
  // When the coast bend or reserved field severs the centre, try the
  // unmodified corridor once under the very same grade and flood limits.
  if (graph.edges.empty() &&
      (layout.kind == Kind::Farm || layout.kind == Kind::Coastal)) {
    auto fallback = grow(layout, sample, false);
    fallback.expanded += graph.expanded;
    return fallback;
  }
  return graph;
}

Route navigate(const Graph &g, unsigned from, unsigned to, Mode mode) {
  if (from >= g.nodes.size() || to >= g.nodes.size())
    throw std::out_of_range("road node");
  auto adjacency = links(g);
  using Item = std::pair<double, unsigned>;
  std::priority_queue<Item, std::vector<Item>, std::greater<>> queue;
  std::vector<double> best(g.nodes.size(), inf);
  std::vector<std::pair<unsigned, unsigned>> previous(g.nodes.size());
  best[from] = 0;
  queue.emplace(0., from);
  while (!queue.empty()) {
    auto [t, i] = queue.top();
    queue.pop();
    if (t > best[i])
      continue;
    if (i == to) {
      Route route{t, {to}, {}};
      while (i != from) {
        auto [j, e] = previous[i];
        route.edges.push_back(e);
        route.nodes.push_back(j);
        i = j;
      }
      std::reverse(route.nodes.begin(), route.nodes.end());
      std::reverse(route.edges.begin(), route.edges.end());
      return route;
    }
    for (auto [j, k] : adjacency[i]) {
      auto &e = g.edges[k];
      if ((mode == Mode::Pedestrian && e.road == Road::Highway) ||
          (mode == Mode::Vehicle && e.road == Road::Path))
        continue;
      double length = 0;
      for (size_t l = 1; l < e.line.size(); ++l)
        length += glm::distance(e.line[l], e.line[l - 1]);
      double time =
          t + length / (mode == Mode::Vehicle ? rule(e.road).speed : 1.4);
      if (time < best[j]) {
        best[j] = time;
        previous[j] = {i, k};
        queue.emplace(time, j);
      }
    }
  }
  return {};
}
} // namespace omg::city
