#include "engine/settlement/access.hpp"
#include "engine/settlement/metro/stages.hpp"
#include <algorithm>
#include <cmath>
#include <queue>
#include <tuple>

namespace omg::city::metro {
namespace {
using enum StreetClass;
using D = glm::dvec3;
unsigned other(const Link &l, unsigned i) { return l.a == i ? l.b : l.a; }

struct Route {
  StreetClass kind{Collector};
  bool transit{}, rail{}, freight{}, farmTrack{};
};

// One surveyed portal per side. Opposite directions differ by two.
// Links can cross water only at a surveyed bridge site.
struct Backbone {
  const Plan &p;
  std::vector<std::array<unsigned, 4>> ports;
  std::vector<Route> routes;
  struct Cost {
    double best{std::numeric_limits<double>::infinity()};
    unsigned entry{none}, prev{none};
  };
  std::vector<Cost> costs;
  std::vector<unsigned> touched;

  explicit Backbone(const Plan &plan)
      : p(plan), ports(p.cells.size(), {none, none, none, none}),
        routes(p.links.size()), costs(2 * p.cells.size()) {
    for (unsigned i = 0; i < p.links.size(); ++i) {
      auto &l = p.links[i];
      auto a = std::min(l.a, l.b), b = std::max(l.a, l.b);
      bool y = a % p.side == b % p.side;
      if (a == b || b >= p.cells.size() || (!y && a / p.side != b / p.side) ||
          ports[a][y] != none || ports[b][y + 2] != none ||
          (l.crossing == Crossing::Surface
               ? b - a != (y ? p.side : 1u)
               : l.crossing != Crossing::RiverBridge || l.deck.size() < 2))
        throw std::invalid_argument("invalid or duplicate metropolitan port");
      ports[a][y] = ports[b][y + 2] = i;
      // Intermediate distributor spines about 2 km apart, anchored to the
      // local origin. Bridges and rural approaches are never local streets.
      auto line = y ? a % p.side : a / p.side;
      if ((line + 4 - p.side / 2 % 4) % 4 == 0 ||
          l.crossing == Crossing::RiverBridge || !p.cells[a].built() ||
          !p.cells[b].built())
        routes[i].kind = Secondary;
    }
  }

  // A* with incoming axis in the state. End-to-end chord length is a
  // consistent lower bound: all terrain, transfer and turn costs are positive.
  // The second pass penalizes the spokes to favor independent lateral links.
  void route(unsigned source, unsigned target, Route demand, bool lateral) {
    if (source == target)
      return;
    auto distance = [&](unsigned a, unsigned b) {
      return glm::distance(p.cells[a].center, p.cells[b].center);
    };
    // Most administrative cells are outside the urban search area.
    // Reset the previous search's touched states, not the entire raster.
    for (auto key : touched)
      costs[key] = {};
    touched.clear();
    using Item = std::tuple<double, double, unsigned>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> open;
    for (unsigned axis : {0u, 1u}) {
      unsigned key = 2 * source + axis;
      touched.push_back(key);
      costs[key].best = 0.;
      open.emplace(distance(source, target), 0., key);
    }
    while (!open.empty()) {
      auto [_, g, key] = open.top();
      open.pop();
      if (g != costs[key].best)
        continue;
      unsigned here = key / 2;
      if (here == target) {
        for (; key / 2 != source; key = costs[key].prev) {
          auto &r = routes[costs[key].entry];
          r.kind = std::min(r.kind, demand.kind);
          r.transit |= demand.transit;
          r.rail |= demand.rail;
          r.freight |= demand.freight;
        }
        return;
      }
      for (unsigned d = 0; d < 4; ++d) {
        unsigned i = ports[here][d];
        if (i == none)
          continue;
        auto &l = p.links[i];
        unsigned next = other(l, here), to = 2 * next + (d % 2);
        auto &a = p.cells[here], &b = p.cells[next];
        double factor = 1. + 2. * (a.slope + b.slope) +
                        (l.crossing == Crossing::RiverBridge ? .5 : 0.) +
                        (lateral && routes[i].kind == Primary ? .85 : 0.) +
                        (demand.freight && b.density > .8 ? .35 : 0.);
        double candidate = g + distance(here, next) * factor +
                           (key % 2 == d % 2 ? 0. : 1.6 * p.pitch);
        if (candidate >= costs[to].best)
          continue;
        if (!std::isfinite(costs[to].best))
          touched.push_back(to);
        costs[to] = {candidate, i, key};
        open.emplace(candidate + distance(next, target), candidate, to);
      }
    }
    throw std::runtime_error("metropolitan center has no surveyed road access");
  }

  void assign() {
    std::vector<std::pair<double, unsigned>> ring;
    for (auto &c : p.centers) {
      if (c.cell == p.core)
        continue;
      auto delta = p.cells.at(c.cell).center - p.cells[p.core].center;
      bool rural =
          c.role == Function::Village || c.role == Function::Agriculture;
      bool cargo =
          c.role == Function::Logistics || c.role == Function::Industry;
      bool rail = c.role == Function::Transit ||
                  c.role == Function::Commercial ||
                  c.role == Function::HighDensity;
      route(p.core, c.cell,
            {rural ? Secondary : Primary, !rural && !cargo,
             rail && p.scale >= Scale::SmallCity, cargo || rural},
            false);
      if (p.cells[c.cell].urban() && !rural)
        ring.emplace_back(std::atan2(delta.y, delta.x), c.cell);
    }
    std::ranges::sort(ring);
    for (size_t i = 1; i < ring.size(); ++i)
      route(ring[i - 1].second, ring[i].second, {Secondary, true}, true);
    if (ring.size() > 2)
      route(ring.back().second, ring.front().second, {Secondary, true}, true);
  }
};

struct Vertex {
  unsigned node{none};
  std::array<unsigned, 2> next{none, none}; // east and north outgoing streets
};
struct Lattice {
  Plan &p;
  const Backbone &backbone;
  unsigned stride;
  std::vector<Vertex> vertices;
  Lattice(Plan &plan, const Backbone &b)
      : p(plan), backbone(b), stride(4 * p.side + 1),
        vertices(size_t(stride) * stride) {}

  unsigned address(unsigned cell, unsigned u, unsigned v) const {
    return (4 * (cell / p.side) + v) * stride + 4 * (cell % p.side) + u;
  }
  unsigned node(unsigned cell, unsigned u, unsigned v) {
    auto &c = p.cells[cell];
    auto k = address(cell, u, v);
    auto &index = vertices[k].node;
    auto blend = [u, v](const auto &q) {
      return glm::mix(glm::mix(q[0], q[1], u * .25),
                      glm::mix(q[3], q[2], u * .25), v * .25);
    };
    Point point = blend(c.corners);
    double h = blend(c.heights);
    if (index != none) {
      auto &prev = p.nodes[index];
      if (glm::distance(point, prev.point) > 1.e-6 ||
          std::abs(prev.elevation - h) > 1.e-6)
        throw std::invalid_argument("inconsistent metropolitan seam");
      return index;
    }
    // The centered lattice address survives a change in the raster apron.
    Id x = k % stride - stride / 2, y = k / stride - stride / 2;
    Id id = derive(p.id, 2510, (x << 32) | y);
    index = unsigned(p.nodes.size());
    p.nodes.push_back({id, point, h, cell});
    return index;
  }
  unsigned edge(unsigned cell, unsigned a, unsigned b, Route r,
                Crossing crossing, double width) {
    auto &u = p.nodes[a], &v = p.nodes[b];
    double length = glm::distance(u.point, v.point);
    double grade = r.kind <= UrbanExpressway ? .07 : r.kind == Ramp ? .10 : .12;
    if (!(length > .01 && std::isfinite(length) &&
          std::abs(u.elevation - v.elevation) <= grade * length + .0001))
      throw std::runtime_error(
          "metropolitan road exceeds grade or is degenerate");
    auto [x, y] = std::minmax(u.id, v.id);
    auto id = derive(derive(x, 2511), 2512, y);
    auto i = unsigned(p.streets.size());
    p.streets.push_back({id, a, b, cell, r.kind, crossing, width, r.transit,
                         r.rail, r.freight, r.farmTrack});
    return i;
  }
  void surface(unsigned cell, unsigned u, unsigned v, unsigned axis,
               Route route) {
    auto &index = vertices[address(cell, u, v)].next[axis];
    auto a = node(cell, u, v), b = node(cell, u + 1 - axis, v + axis);
    constexpr std::array<double, 7> widths{20., 16., 26., 18., 12., 8., 7.};
    if (index == none)
      index = edge(cell, a, b, route, Crossing::Surface,
                   route.farmTrack ? standard(RoadClass::Agricultural).width
                                   : widths[unsigned(route.kind)]);
    else {
      auto &s = p.streets[index];
      s.kind = std::min(s.kind, route.kind);
      s.width = widths[unsigned(s.kind)];
    }
  }

  // Each district chooses cuts independently, but all four sides publish
  // every quarter-station. A minor street may end in a T, never in a gap.
  unsigned cuts(unsigned i, unsigned axis) const {
    auto &c = p.cells[i];
    auto role = p.districts.at(c.district).role;
    constexpr unsigned base = 0b10101;
    if (p.pitch < 320. || c.pattern == Pattern::Farm ||
        role == Function::Industry || role == Function::Logistics ||
        role == Function::Agriculture)
      return base;
    auto h = derive(c.id, 2513, axis);
    if (role == Function::Village) {
      // At a rural crossroads, four very deep blocks can leave the square
      // larger than the housing it serves. Break up the market frontages.
      // Continue one set of short lanes out to the next field boundary.
      auto &center = p.centers[p.districts[c.district].center];
      if (i == center.cell)
        return 0b11111;
      auto d = p.cells[center.cell].center - c.center;
      auto along = [&](unsigned side) {
        auto u = c.corners[side] - c.corners[0];
        return std::abs(glm::dot(d, glm::normalize(u)));
      };
      unsigned narrow = along(1) > along(3) ? 0 : 1;
      if (axis == narrow)
        return 0b11111;
      return h & 1 ? base | (h & 2 ? 0b01000 : 0b00010) : base;
    }
    auto fine = c.density +
                .12 * (p.policy.blockSize[0] - p.policy.blockSize[2]) +
                (double(h & 255) / 255. - .5) * .25;
    if (c.fabric != none) {
      auto &f = p.fabric.at(c.fabric);
      fine += .24 * f.historic + .14 * f.core;
    }
    if (fine > .72)
      return 0b11111;
    if (fine < .33)
      return base;
    return base | (h & 256 ? 0b01000 : 0b00010);
  }
  void streets(unsigned i) {
    auto &c = p.cells[i];
    std::array<bool, 4> tracks{};
    if (!c.built()) {
      c.throughRoad = std::ranges::any_of(backbone.ports[i],
                                          [](auto v) { return v != none; });
      for (unsigned side = 0; side < 4; ++side) {
        // Backbone ports are east/north/west/south, CCW cell edges start
        // on the south. Where possible, share the existing right of way.
        auto j = p.neighbor(i, (side + 1) % 4);
        tracks[side] =
            j != none && (c.farmParent == j || p.cells[j].farmParent == i);
      }
      if (!c.throughRoad && !std::ranges::contains(tracks, true))
        return;
    }
    if (c.terrain != GroundType::Land)
      throw std::invalid_argument("unbuildable metropolitan road endpoint");
    c.node = node(i, 2, 2);
    unsigned major = 0, bus = 0, rail = 0, count = 0;
    for (unsigned axis : {0u, 1u}) {
      unsigned lines = c.built() ? cuts(i, 1 - axis) : 4;
      for (unsigned line = 0; line <= 4; ++line) {
        if (!(lines & (1u << line)))
          continue;
        for (unsigned step = 0; step < 4; ++step) {
          Route r;
          if (line == 2) {
            auto side = axis + (step < 2 ? 2 : 0);
            auto port = backbone.ports[i][side];
            if (port != none) {
              r = backbone.routes[port];
              if (step % 2 == 0) {
                ++count;
                major += r.kind <= Secondary;
                bus += r.transit;
                rail += r.rail;
              }
            } else if (!c.built()) {
              if (!tracks[side])
                continue;
              r = {Local, false, false, true, true};
            }
          } else {
            auto role = p.districts[c.district].role;
            bool homes = role == Function::MediumDensity ||
                         role == Function::LowDensity ||
                         role == Function::Village ||
                         role == Function::HighDensity;
            r.kind = line == 0 || line == 4 ? Local
                     : homes                ? Residential
                                            : Local;
          }
          surface(i, axis ? line : step, axis ? step : line, axis, r);
        }
      }
    }
    c.access = std::min(1., .12 * count + .22 * major);
    c.transit = std::min(1., .29 * bus + .33 * rail);
  }

  void farmAccess(unsigned i) {
    unsigned j = p.cells[i].farmParent;
    if (j == none)
      return;
    bool vertical = i % p.side == j % p.side;
    auto start = address(i, 2, 2);
    unsigned step = vertical ? stride : 1;
    if (j >= p.cells.size() || i == j ||
        (i < j ? address(j, 2, 2) - start : start - address(j, 2, 2)) !=
            4 * step)
      throw std::invalid_argument("invalid farm approach");
    auto &leg = p.farmLegs.emplace_back();
    leg.cell = i;
    for (unsigned k = 0; k < 4; ++k) {
      unsigned base = i < j ? start + k * step : start - (k + 1) * step;
      auto edge = vertices[base].next[vertical];
      if (edge == none)
        throw std::logic_error("missing farm access street");
      leg.streets[k] = edge;
    }
  }

  void bridge(const Link &link, Route r) {
    // Canonical bank order keeps deck station IDs stable when the same
    // crossing is surveyed in the opposite direction.
    auto [i, j] = std::minmax(link.a, link.b);
    bool y = i % p.side == j % p.side;
    auto a = node(i, y ? 2 : 4, y ? 4 : 2);
    auto b = node(j, y ? 2 : 0, y ? 0 : 2);
    const auto last = unsigned(link.deck.size() - 1);
    auto deck = [&](unsigned k) {
      return link.deck[i == link.a ? k : last - k];
    };
    auto endpoint = [&](unsigned v) {
      return D(p.nodes[v].point, p.nodes[v].elevation);
    };
    if (!(glm::distance(endpoint(a), deck(0)) < .001 &&
          glm::distance(endpoint(b), deck(last)) < .001))
      throw std::invalid_argument("metropolitan bridge does not match bank");
    auto identity = derive(derive(p.cells[i].id, 2514), 2515, p.cells[j].id);
    unsigned prev = a;
    for (unsigned k = 1; k <= last; ++k) {
      auto next = b;
      auto owner = 2 * k <= last + 1 ? i : j;
      if (k < last) {
        next = unsigned(p.nodes.size());
        p.nodes.push_back(
            {derive(identity, 2516, k), Point(deck(k)), deck(k).z, owner});
      }
      edge(owner, prev, next, r, Crossing::RiverBridge,
           r.kind == Primary ? 26. : 18.);
      prev = next;
    }
  }

  // Follow a continuous distributor right of way. No expressway crosses an
  // unsurveyed gap. Prefer long runs serving the busy corridors and exclude
  // sharp bends and steep approaches before placing either ramp.
  std::array<std::vector<unsigned>, 2> corridors;
  bool expressway(unsigned axis) {
    auto kind = axis ? UrbanExpressway : MetropolitanExpressway;
    unsigned step = axis ? p.side : 1u, advance = axis ? stride : 1u;
    unsigned start = none, run = 0;
    double best = 0.;
    for (unsigned line = 0; line < p.side; ++line) {
      if (std::ranges::any_of(corridors[axis], [&](auto otherLine) {
            return std::abs(int(line) - int(otherLine)) * p.pitch < 6500.;
          }))
        continue;
      unsigned n = 0;
      double score = 0.;
      Point last{};
      for (unsigned s = 0; s < p.side; ++s) {
        unsigned i = axis ? s * p.side + line : line * p.side + s;
        auto &c = p.cells[i];
        if (!c.urban() || c.slope > .045) {
          n = 0;
          continue;
        }
        unsigned offset = address(i, axis ? 2 : 0, axis ? 0 : 2);
        auto &a = p.nodes[vertices[offset].node];
        auto &b = p.nodes[vertices[offset + 4 * advance].node];
        Point tangent = b.point - a.point;
        double length = glm::length(tangent);
        if (length < 335. ||
            std::abs(b.elevation - a.elevation) > .035 * length) {
          n = 0;
          continue;
        }
        tangent /= length;
        auto entry = backbone.ports[i][axis + 2];
        if (entry == none || p.links[entry].crossing != Crossing::Surface ||
            glm::dot(tangent, last) < .98)
          n = 0;
        // A ramp of the upper corridor must not descend through the lower
        // span. Only an uninterrupted full-height deck may cross that row.
        bool overpass = axis && std::ranges::contains(corridors[0], s);
        if (!n && overpass)
          continue;
        if (!n)
          score = 0.;
        ++n;
        last = tangent;
        score += length * (1. + .35 * c.access + .7 * c.transit);
        if (n >= 6 && score > best && !overpass) {
          start = i - (n - 1) * step;
          best = score;
          run = n;
        }
      }
    }
    if (start == none)
      return false;
    // The two axes pass at separate levels. Each follows a surface arterial
    // but has its own nodes. Access is restricted to the grade-separated
    // terminals and spaced side ramps, with a reserved shoulder at each.
    corridors[axis].push_back(axis ? start % p.side : start / p.side);
    unsigned k = address(start, axis ? 2 : 0, axis ? 0 : 2);
    unsigned span = axis ? 4 : 3;
    unsigned end = run * 4 - span;
    double rise = axis ? 15. : 7.5, width = axis ? 16. : 20.;
    auto vertex = [&](unsigned j) -> Vertex & {
      return vertices[k + j * advance];
    };
    auto street = [&](unsigned j) -> Street & {
      return p.streets[vertex(j).next[axis]];
    };
    auto ground = [&](unsigned j) { return p.nodes[vertex(j).node]; };
    std::vector<unsigned> elevated(end + 1, none);
    for (unsigned j = 0; j <= run * 4; ++j) {
      if (j < run * 4) {
        auto &s = street(j);
        s.kind = Primary;
        s.width = 26.;
        auto &c = p.cells[s.cell];
        c.access = std::max(c.access, .8);
      }
      if (j < span || j > end)
        continue;
      auto v = ground(j);
      v.id = derive(v.id, 2517, axis);
      v.elevation += rise;
      v.elevated = true;
      elevated[j] = unsigned(p.nodes.size());
      p.nodes.push_back(v);
      if (j > span)
        edge(street(j - 1).cell, elevated[j - 1], elevated[j],
             {kind, false, false, true}, Crossing::Viaduct, width);
    }
    auto ramp = [&](unsigned at, int sign) {
      auto root = p.nodes[elevated[at]].id;
      auto prev = elevated[at];
      auto along = glm::normalize(ground(unsigned(int(at) + sign)).point -
                                  ground(at).point);
      auto shift = Point(-along.y, along.x) * (width * .5 + 4.);
      for (unsigned j = 1; j <= span; ++j) {
        unsigned index = unsigned(int(at) + sign * int(j));
        auto &surfaceRoad = street(sign > 0 ? index - 1 : index);
        surfaceRoad.width = width + 16.;
        auto next = vertex(index).node;
        if (j != span) {
          auto v = ground(index);
          v.id = derive(root, 2518, j);
          v.point += shift;
          v.elevation += j == 1 ? rise : 5. * (span - j);
          v.elevated = true;
          next = unsigned(p.nodes.size());
          p.nodes.push_back(v);
        }
        edge(surfaceRoad.cell, prev, next, {Ramp, false, false, true},
             Crossing::Viaduct, 6.);
        prev = next;
      }
    };
    ramp(span, -1);
    ramp(end, 1);
    // A station is a quarter pitch. Target a 2.5 km interchange interval.
    unsigned gap = unsigned(
        std::clamp(std::round(10000. / p.pitch), 12., double(run * 4)));
    for (unsigned j = span + gap; j + gap / 2 < end; j += gap) {
      if (axis && std::ranges::any_of(corridors[0], [&](auto row) {
            return std::abs(int(k / stride + j) - int(row * 4 + 2)) <=
                   int(span + 1);
          }))
        continue;
      ramp(j, (j / gap) % 2 ? 1 : -1);
    }
    return true;
  }

  void blocks(unsigned i) {
    auto &c = p.cells[i];
    if (!c.built())
      return;
    c.firstBlock = unsigned(p.blocks.size());
    auto xCuts = cuts(i, 0), yCuts = cuts(i, 1);
    unsigned bottom = 0;
    for (unsigned top = 1; top <= 4; ++top) {
      if (!(yCuts & (1u << top)))
        continue;
      unsigned left = 0;
      for (unsigned right = 1; right <= 4; ++right) {
        if (!(xCuts & (1u << right)))
          continue;
        auto &b = p.blocks.emplace_back();
        b.cell = i;
        b.id = derive(c.id, 2519,
                      left | (bottom << 3) | (right << 6) | (top << 9));
        unsigned x = right - left, y = top - bottom;
        unsigned addr = address(i, left, bottom);
        b.nodes = {vertices[addr].node, vertices[addr + x].node,
                   vertices[addr + x + y * stride].node,
                   vertices[addr + y * stride].node};
        // Capture road widths only after both neighbors and all interchanges
        // have had a chance to upgrade shared streets.
        for (unsigned side = 0; side < 4; ++side) {
          auto edgeStart = addr + (side == 1 ? x : side == 2 ? y * stride : 0);
          unsigned axis = side % 2;
          for (unsigned j = 0; j < (axis ? y : x); ++j) {
            auto road =
                vertices[edgeStart + (axis ? j * stride : j)].next[axis];
            auto w = float(.5 * p.streets.at(road).width);
            if (w > b.halfWidth[side]) {
              if (j)
                b.otherFrontage[side] = b.frontage[side];
              b.frontage[side] = road;
              b.halfWidth[side] = w;
            } else
              b.otherFrontage[side] = road;
          }
        }
        b.area = p.area(p.outline(b));
        left = right;
      }
      bottom = top;
    }
    c.blockCount = unsigned(p.blocks.size()) - c.firstBlock;
  }
};
} // namespace

void connect(Plan &p) {
  if (!(p.pitch > 0. && std::isfinite(p.pitch)) || !p.side || p.side % 2 == 0 ||
      size_t(p.side) * p.side != p.cells.size() || p.core >= p.cells.size() ||
      !p.cells[p.core].built() || !p.nodes.empty() || !p.streets.empty() ||
      !p.blocks.empty())
    throw std::invalid_argument("invalid metropolitan street source");
  Backbone backbone(p);
  backbone.assign();
  Lattice grid(p, backbone);
  auto count = std::ranges::count_if(p.cells, &Neighborhood::built);
  p.streets.reserve(count * 34);
  p.nodes.reserve(count * 17);
  p.blocks.reserve(count * 12);
  for (unsigned i = 0; i < p.cells.size(); ++i)
    grid.streets(i);
  for (unsigned i = 0; i < p.cells.size(); ++i)
    grid.farmAccess(i);
  for (unsigned i = 0; i < p.links.size(); ++i)
    if (p.links[i].crossing == Crossing::RiverBridge)
      grid.bridge(p.links[i], backbone.routes[i]);
  if (p.scale >= Scale::MediumCity) {
    double area = 0.;
    for (auto &cell : p.cells)
      if (cell.urban())
        area += cell.area;
    // Budget roughly one reserved corridor per ten kilometres of city width
    // along each axis. In fragmented terrain suitable runs may be scarcer.
    auto limit = std::clamp(std::round(std::sqrt(area) / 10000.), 1., 5.);
    for (unsigned axis = p.scale >= Scale::LargeCity ? 0 : 1; axis <= 1; ++axis)
      for (unsigned line = 0; line < limit; ++line)
        if (!grid.expressway(axis))
          break;
  }
  for (unsigned i = 0; i < p.cells.size(); ++i)
    grid.blocks(i);
}
} // namespace omg::city::metro
