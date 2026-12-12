#include "game/runtime/metro_streetscape.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

namespace omg::city::metro {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
constexpr D up{0, 0, 1};
constexpr double asphaltHeight = .16, curb = .13, parapet = .38;
constexpr V asphalt{.074, .081, .088}, paving{.49, .465, .41},
    white{.88, .86, .75}, yellow{.95, .58, .076}, cement{.39, .39, .36},
    steel{.107, .127, .132}, timber{.225, .122, .065};
Point left(Point u) { return {-u.y, u.x}; }
double cross(Point a, Point b) { return a.x * b.y - a.y * b.x; }
double sample(Id id, Id tag) {
  return double(derive(id, 3110, tag) >> 11) * 0x1p-53;
}

struct Geometry {
  Mesh &m;
  void vertex(D pos, D n, D t, V color) {
    m.vertices.push_back({V(pos), V(n), color, {0, .78f}, {}, {V(t), 1}});
  }
  void face(D a, D b, D c, D d, V color) {
    auto i = unsigned(m.vertices.size());
    auto normal = glm::cross(b - a, c - a);
    if (glm::dot(normal, normal) < 1.e-14)
      return;
    auto n = glm::normalize(normal), t = glm::normalize(b - a);
    for (auto point : {a, b, c})
      vertex(point, n, t, color);
    m.indices.insert(m.indices.end(), {i, i + 1, i + 2});
    if (c != d) {
      vertex(d, n, t, color);
      m.indices.insert(m.indices.end(), {i, i + 2, i + 3});
    }
  }
  void box(D center, Point axis, double length, double width, double height,
           V color) {
    auto x = D(axis, 0) * (.5 * length), y = D(left(axis), 0) * (.5 * width);
    auto a = center - .5 * height * up, h = height * up;
    std::array base{a - x - y, a + x - y, a + x + y, a - x + y};
    for (unsigned i = 0; i < 4; ++i) {
      auto b = base[i], c = base[(i + 1) % 4];
      face(b, c, c + h, b + h, color);
    }
    face(base[0] + h, base[1] + h, base[2] + h, base[3] + h, color);
    face(base[3], base[2], base[1], base[0], color * .73f);
  }
  // Shared ring normals keep clustered crowns inexpensive enough for linear
  // parks.
  void crown(D center, double radius, double height, Id seed, V color,
             unsigned sides) {
    const auto first = unsigned(m.vertices.size());
    vertex(center - height * up, -up, {1, 0, 0}, color * .6f);
    const double phase = 6.28 * sample(seed, 1);
    for (unsigned ring = 0; ring < 2; ++ring) {
      for (unsigned j = 0; j < sides; ++j) {
        double angle = phase + (j + .38 * ring) * 2. * std::numbers::pi / sides;
        Point dir{std::cos(angle), std::sin(angle)};
        auto k = 2 + ring * sides + j;
        auto width = radius * (.71 + .37 * sample(seed, k));
        auto z = height * (.29 * sample(seed, 50 + k) + .78 * ring - .55);
        auto n = D(dir * .8, ring ? .6 : -.6);
        auto tint = float(.56 + .29 * ring + .24 * sample(seed, 100 + k));
        vertex(center + D(dir * width, z), n, D(left(dir), 0), color * tint);
      }
    }
    auto tip = unsigned(m.vertices.size());
    vertex(center + height * up, up, {1, 0, 0}, color * 1.13f);
    for (unsigned j = 0; j < sides; ++j) {
      unsigned a = first + 1 + j, b = first + 1 + (j + 1) % sides;
      m.indices.insert(m.indices.end(),
                       {first, b, a, a, b, a + sides, b, b + sides, a + sides,
                        a + sides, b + sides, tip});
    }
  }
  void tree(D base, Id id, double size, bool close) {
    constexpr std::array colors{V{.071, .198, .063}, V{.128, .24, .074},
                                V{.074, .167, .088}, V{.163, .282, .07},
                                V{.045, .135, .074}};
    auto color = colors[id % colors.size()];
    auto radius = size * (.33 + .18 * sample(id, 0));
    auto center = base + up * (size * .7);
    if (close) {
      box(base + up * (size * .3), {1, 0}, .048 * size, .048 * size, .66 * size,
          timber * .67f);
      crown(center, radius, size * .36, id, color, 8);
      double angle = sample(id, 11) * 6.28;
      D shift = D(std::cos(angle), std::sin(angle), -.23) * (.68 * radius);
      for (unsigned i = 0; i < 2; ++i)
        crown(center + shift * (i ? 1. : -1.), .58 * radius, size * .24,
              derive(id, 3111, i), color * (i ? .88f : 1.08f), 5);
    } else {
      // A tapered triangular trunk with shared vertices in the middle LOD.
      unsigned first = unsigned(m.vertices.size());
      for (Point dir : {Point{1., 0.}, Point{-.5, .866}, Point{-.5, -.866}}) {
        for (double t : {0., 1.})
          vertex(base + D(dir * (size * (.046 - .02 * t)), size * .65 * t),
                 D(dir, 0), up, timber * .65f);
      }
      for (unsigned i = 0; i < 6; i += 2) {
        unsigned a = first + i, b = first + (i + 2) % 6;
        m.indices.insert(m.indices.end(), {a, b, b + 1, a, b + 1, a + 1});
      }
      crown(center, radius, size * .36, id, color, 5);
    }
  }
  void lamp(D base, Point toward, double h) {
    auto head = base + up * h;
    box(base + .25 * up, toward, .31, .31, .58, steel * .72f);
    box(base + up * (.5 * h + .2), toward, .145, .145, h - .4, steel);
    box(head + D(toward * .75, 0), toward, 1.62, .13, .105, steel);
    box(head + D(toward * 1.63, -.055), toward, .82, .39, .17, cement);
    face(head + D(toward * 1.3 + left(toward) * .16, -.15),
         head + D(toward * 1.95 + left(toward) * .16, -.15),
         head + D(toward * 1.95 - left(toward) * .16, -.15),
         head + D(toward * 1.3 - left(toward) * .16, -.15), white);
  }
};

// Urban cross sections reserve a real width for pedestrians on each edge.
double carriageway(const Street &s) {
  double half = s.width * .5;
  if (s.crossing == Crossing::Viaduct)
    return half - parapet;
  return half - std::clamp(s.width * .145, 1., 3.);
}

// Every arm is expressed looking out of a junction. Its cut has to clear
// both adjacent rights of way even on the sheared street lattice.
struct Arm {
  unsigned road;
  Point dir;
  double angle, length, cut{};
  bool forward{};
};
struct Trim {
  double begin{}, end{};
  bool crossA{}, crossB{};
};
using Trims = std::unordered_map<unsigned, Trim>;
struct Junction {
  std::vector<Arm> arms;
  unsigned owner{none};
  void add(unsigned street, Point delta) {
    owner = std::min(owner, street);
    arms.push_back({street, glm::normalize(delta), std::atan2(delta.y, delta.x),
                    glm::length(delta)});
  }
  void prepare(const Plan &p, unsigned node, Trims &trims) {
    if (arms.size() < 2)
      return;
    std::ranges::sort(arms, {}, &Arm::angle);
    // Each curb return must clear the complete outer edge of the next
    // approach. A wider road across the junction can move that edge, so
    // propagate the projected setback around all incident arms.
    for (unsigned pass = 0; pass < 8; ++pass) {
      bool changed = false;
      for (auto &a : arms) {
        auto &road = p.streets[a.road];
        double extent = .9;
        for (auto &b : arms) {
          if (a.road == b.road)
            continue;
          double cs = glm::dot(a.dir, b.dir);
          double sn = std::abs(cross(a.dir, b.dir));
          double half = p.streets[b.road].width * .5;
          if (cs > -.86)
            extent = std::max(
                extent,
                (half + road.width * .5 * cs) / std::max(.25, sn) + 1.6);
          extent = std::max(extent, b.cut * cs + half * sn + .75);
        }
        auto limit = road.crossing == Crossing::RiverBridge ? 2.8 : .43;
        extent = std::min(extent, a.length * limit);
        if (extent > a.cut + .001) {
          a.cut = extent;
          changed = true;
        }
      }
      if (!changed)
        break;
    }
    // A wide, oblique bridge landing can consume more than one surveyed
    // station. Clip whole stations first, then sample the actual lip grade.
    for (auto &a : arms) {
      a.forward = p.streets[a.road].a == node;
      while (a.cut > a.length - .15) {
        auto &s = p.streets[a.road];
        auto next = a.forward ? a.road + 1 : a.road - 1;
        if (next >= p.streets.size() ||
            p.streets[next].crossing != Crossing::RiverBridge ||
            (a.forward ? p.streets[next].a != s.b : p.streets[next].b != s.a)) {
          a.cut = a.length - .15;
          break;
        }
        trims[a.road].begin = a.length;
        a.cut = std::max(.15, a.cut - a.length);
        a.road = next;
        auto &t = p.streets[next];
        a.length = glm::distance(p.nodes[t.a].point, p.nodes[t.b].point);
      }
      auto &trim = trims[a.road];
      (a.forward ? trim.begin : trim.end) = a.cut;
      (a.forward ? trim.crossA : trim.crossB) = arms.size() > 2;
    }
  }
};

// network.cpp emits a cell-sorted surface prefix, then ordered bridge and
// flyover chains. Three bounded row queries also find unbuilt rural links,
// which have no block frontages. Never walk a city-sized graph per mesh.
using Junctions = std::unordered_map<unsigned, Junction>;
Junctions junctions(const Plan &p, unsigned cell,
                    std::span<const unsigned> roads, Trims &trims) {
  Junctions local;
  for (auto id : roads) {
    auto &s = p.streets[id];
    if (s.crossing == Crossing::Surface) {
      local.try_emplace(s.a);
      local.try_emplace(s.b);
    }
  }
  if (local.empty())
    return local;
  auto add = [&](unsigned id) {
    auto &s = p.streets[id];
    auto delta = p.nodes[s.b].point - p.nodes[s.a].point;
    if (auto i = local.find(s.a); i != local.end())
      i->second.add(id, delta);
    if (auto i = local.find(s.b); i != local.end())
      i->second.add(id, -delta);
  };
  for (unsigned row : {p.neighbor(cell, 0), cell, p.neighbor(cell, 2)}) {
    if (row == none)
      continue;
    unsigned begin = row - (row % p.side != 0),
             end = row + (row % p.side + 1 < p.side);
    auto it = std::lower_bound(p.streets.begin(), p.streets.end(), begin,
                               [](const Street &s, unsigned key) {
                                 return s.crossing == Crossing::Surface &&
                                        s.cell < key;
                               });
    for (; it != p.streets.end() && it->cell <= end &&
           it->crossing == Crossing::Surface;
         ++it)
      add(unsigned(it - p.streets.begin()));
  }
  // Bridge landings are always midpoints of their owning bank page.
  for (auto id : roads)
    if (p.streets[id].crossing == Crossing::RiverBridge)
      add(id);
  for (auto &[node, junction] : local)
    junction.prepare(p, node, trims);
  return local;
}

// A sidewalk on a shared edge must sample the same side of the terrain crease
// regardless of which street or page requested that corner.
double terrain(const Plan &p, unsigned cell, Point pos) {
  for (unsigned step = 0; step < 2; ++step) {
    auto &q = p.cells[cell].corners;
    unsigned next = cell;
    for (unsigned j = 0; j < 4; ++j)
      if (cross(q[(j + 1) % 4] - q[j], pos - q[j]) < -1.e-7) {
        next = p.neighbor(cell, j);
        break;
      }
    if (next == cell || next == none ||
        p.cells[next].pattern == Pattern::Outside)
      break;
    cell = next;
  }
  return ground(p.cells[cell], pos);
}

struct Road {
  const Plan &p;
  const Street &s;
  const Node &a, &b;
  double length;
  Point dir, normal, start, end;
  D origin;
  double rise{};
  Road(const Plan &plan, unsigned id)
      : p(plan), s(p.streets[id]), a(p.nodes[s.a]), b(p.nodes[s.b]),
        length(glm::distance(a.point, b.point)),
        dir((b.point - a.point) / length), normal(left(dir)), start(normal),
        end(normal), origin(a.point, a.elevation) {
    if (s.crossing == Crossing::Surface)
      return;
    auto miter = [&](const Street &other) {
      if (other.kind != s.kind || other.crossing != s.crossing)
        return normal;
      auto v = glm::normalize(p.nodes[other.b].point - p.nodes[other.a].point);
      return (normal + left(v)) / std::max(1.6, 1. + glm::dot(v, dir));
    };
    if (id && p.streets[id - 1].b == s.a)
      start = miter(p.streets[id - 1]);
    if (id + 1 < p.streets.size() && p.streets[id + 1].a == s.b)
      end = miter(p.streets[id + 1]);
  }
  D at(double x, double y, double lift = 0.) const {
    double t = x / length;
    auto pos =
        glm::mix(Point(origin), b.point, t) + glm::mix(start, end, t) * y;
    double z = s.crossing == Crossing::Surface
                   ? terrain(p, s.cell, pos)
                   : std::lerp(origin.z + y * rise, b.elevation, t);
    return {pos, z + asphaltHeight + lift};
  }
};

// The road graph joins a side ramp at the expressway centerline. Cut
// both ramp shoulders against the outside of the actual mitered deck, so
// neither a second deck nor the side barrier blocks the exit. The first
// span of the ramp and its host segment have the same cell owner.
struct Interchanges {
  struct Mouth {
    D center, across;
  };
  struct Opening {
    double sign, low, high;
  };
  std::unordered_map<unsigned, Mouth> mouths;
  std::unordered_map<unsigned, Opening> openings;
  Interchanges(const Plan &p, std::span<const unsigned> roads) {
    for (auto id : roads) {
      if (p.streets[id].kind != StreetClass::Ramp)
        continue;
      Road r(p, id);
      for (auto other : roads) {
        auto &s = p.streets[other];
        if (s.kind > StreetClass::UrbanExpressway ||
            (s.a != r.s.a && s.b != r.s.a))
          continue;
        Road deck(p, other);
        if ((glm::dot(deck.dir, r.dir) > 0.) != (s.a == r.s.a))
          continue;
        double sign = glm::dot(deck.normal, r.dir) > 0. ? 1. : -1.;
        auto edge = sign * s.width * .5;
        Point start{deck.at(0., edge)},
            along = Point(deck.at(deck.length, edge)) - start;
        auto station = [&](double y) {
          Point a{r.at(0., y)}, across = Point(r.at(r.length, y)) - a;
          auto denom = cross(along, across);
          if (std::abs(denom) < 1.e-5)
            throw std::logic_error("parallel metropolitan ramp");
          return deck.length *
                 std::clamp(cross(a - start, across) / denom, 0., 1.);
        };
        auto right = station(-r.s.width * .5), left = station(r.s.width * .5);
        auto a = deck.at(right, edge, -asphaltHeight),
             b = deck.at(left, edge, -asphaltHeight);
        mouths[id] = {.5 * (a + b), (b - a) / r.s.width};
        openings[other] = {sign, std::min(right, left), std::max(right, left)};
        break;
      }
    }
  }
  void fit(Road &r, unsigned id) const {
    auto it = mouths.find(id);
    if (it == mouths.end())
      return;
    auto &mouth = it->second;
    r.origin = mouth.center;
    r.start = Point(mouth.across);
    r.rise = mouth.across.z;
    r.length = glm::distance(Point(r.origin), r.b.point);
  }
};

struct Scene : Geometry {
  const Plan &p;
  const Page &page;
  Point focus;
  double radius;
  const Interchanges &interchanges;
  std::vector<std::pair<unsigned, Point>> entrances;
  void protectEntrances() {
    // A shared sidewalk serves doors on both sides. Consult just those
    // neighboring lots that face a street we own, even across an LOD change.
    for (auto &lot : page.lots)
      entrances.emplace_back(lot.street, lot.access);
    if (!p.cells[page.cell].built())
      return;
    for (unsigned edge = 0; edge < 4; ++edge) {
      auto other = p.neighbor(page.cell, edge);
      if (other == none || !p.cells[other].built())
        continue;
      auto shared = [&](unsigned id) {
        return id != none && p.streets[id].cell == page.cell;
      };
      if (!std::ranges::any_of(p.blocksOf(other), [&](auto &b) {
            auto side = (edge + 2) % 4;
            return shared(b.frontage[side]) || shared(b.otherFrontage[side]);
          }))
        continue;
      for (auto &lot : generate(p, other).lots)
        if (shared(lot.street))
          entrances.emplace_back(lot.street, lot.access);
    }
  }
  bool near(Point point, double margin = 0.) const {
    auto d = point - focus;
    return radius > 0. &&
           glm::dot(d, d) < (radius + margin) * (radius + margin);
  }

  // The sidewalk runs to the left of the given inner edge.
  void sidewalk(D a, D b, D outerA, D outerB) {
    auto h = curb * up;
    face(a + h, b + h, outerB + h, outerA + h, paving);
    face(a, b, b + h, a + h, cement);
    face(outerB - .2 * up, outerA - .2 * up, outerA + h, outerB + h,
         cement * .8f);
  }
  void junction(unsigned node, const Junction &j) {
    if (j.arms.size() < 2)
      return;
    auto &n = p.nodes[node];
    D center{n.point, n.elevation + asphaltHeight};
    struct Edge {
      D inner, outer;
    };
    auto edge = [&](const Arm &arm, double side) {
      Road r(p, arm.road);
      auto x = arm.cut;
      if (!arm.forward) {
        x = r.length - x;
        side = -side;
      }
      return Edge{r.at(x, side * carriageway(r.s)),
                  r.at(x, side * .5 * r.s.width)};
    };
    auto join = [&](Edge a, Edge b) {
      face(center, a.inner, b.inner, b.inner, asphalt);
      sidewalk(b.inner, a.inner, b.outer, a.outer);
    };
    for (unsigned k = 0; k < j.arms.size(); ++k) {
      auto &a = j.arms[k], &b = j.arms[(k + 1) % j.arms.size()];
      auto rightEdge = edge(a, -1), from = edge(a, 1), to = edge(b, -1);
      face(center, rightEdge.inner, from.inner, from.inner, asphalt);
      // Round the outside of a bend, where a single chord could cut through
      // the node. Ordinary four-way junctions only need the inner chamfer.
      double gap = b.angle - a.angle;
      if (gap < 0.)
        gap += 2. * std::numbers::pi;
      if (gap > std::numbers::pi + .22) {
        auto dir =
            Point{std::cos(a.angle + .5 * gap), std::sin(a.angle + .5 * gap)};
        auto midpoint = [&](double distance) {
          auto point = n.point + dir * distance;
          return D(point, terrain(p, n.cell, point) + asphaltHeight);
        };
        auto &s = p.streets[a.road], &t = p.streets[b.road];
        Edge mid{midpoint(.5 * (carriageway(s) + carriageway(t))),
                 midpoint(.25 * (s.width + t.width))};
        join(from, mid);
        join(mid, to);
      } else {
        join(from, to);
      }
    }
  }

  void lines(const Road &r, double begin, double end, bool crossA,
             bool crossB) {
    auto &s = r.s;
    auto width = carriageway(s);
    bool surface = s.crossing == Crossing::Surface;
    bool major = s.kind <= StreetClass::Secondary;
    bool detailed = near(.5 * (r.a.point + r.b.point), .5 * r.length);
    auto stripe = [&](double a, double b, double y, double w, V color) {
      if (a + .01 < b)
        face(r.at(a, y - w * .5, .026), r.at(b, y - w * .5, .026),
             r.at(b, y + w * .5, .026), r.at(a, y + w * .5, .026), color);
    };
    auto crossing = [&](double x, double sense) {
      bool zebra =
          surface && near(Point(r.at(x, 0.))) && p.cells[s.cell].built();
      if (!zebra)
        return major ? 1.6 : .7;
      auto n = std::max(2, int(std::round(2. * (width - .27) / .89)));
      double spacing = 2. * (width - .27) / n;
      auto a = x + .32 * sense, b = x + (major ? 3.8 : 2.9) * sense;
      for (int i = 0; i < n; ++i)
        stripe(std::min(a, b), std::max(a, b),
               -width + .27 + (i + .5) * spacing, .51 * spacing, white);
      if (width > 3.3) {
        double stop = b + sense * .94;
        stripe(stop - .18, stop + .18, sense * width * .5, width - .45, white);
      }
      return major ? 5.5 : 4.5;
    };
    auto a = begin + (crossA ? crossing(begin, 1.) : 0.);
    auto b = end - (crossB ? crossing(end, -1.) : 0.);
    if (b - a < 1. || s.kind == StreetClass::Residential)
      return;
    if (s.kind == StreetClass::Ramp) {
      for (double sign : {1., -1.})
        stripe(a, b, sign * (width - .23), .18, white);
      return;
    }
    if (major && detailed) {
      for (double sign : {1., -1.})
        stripe(a, b, .18 * sign, .15, yellow);
    } else if (width > 3. || detailed)
      stripe(a, b, 0., major ? .36 : .16, major || width > 3. ? yellow : white);
    if (major) {
      for (double sign : {1., -1.}) {
        stripe(a, b, sign * (width - .29), .17, white);
        if (width < 6.)
          continue;
        int lanes = width > 9. ? 3 : 2;
        for (int lane = 1; lane < lanes; ++lane) {
          double offset = sign * lane * width / lanes;
          double step = detailed ? 10. : 15.;
          for (double x = a + 1.6; x < b - 1.; x += step)
            stripe(x, std::min(b, x + .42 * step), offset, .16, white);
        }
      }
    }
    if (!(surface && detailed && major && b - a > 32.))
      return;
    for (double sign : {-1., 1.}) {
      if (!(sign < 0 ? crossA : crossB))
        continue;
      double tip = (sign < 0 ? a : b) - sign * 3.5;
      if (!near(Point(r.at(tip, 0.))))
        continue;
      int lanes = std::max(1, int(std::round(width / 3.4)));
      for (int lane = 0; lane < lanes; ++lane) {
        auto y = -sign * (lane + .5) * width / lanes;
        double x = tip - sign * 2.;
        stripe(std::min(x, x - sign * 3.), std::max(x, x - sign * 3.), y, .28,
               white);
        auto arrow = r.at(tip, y, .026);
        face(arrow, r.at(x, y + .69 * sign, .026),
             r.at(x, y - .69 * sign, .026), r.at(x, y - .69 * sign, .026),
             white);
      }
    }
  }

  void avenue(unsigned id, const Road &r, double begin, double end) {
    if (!p.cells[r.s.cell].built() || end - begin < 14.)
      return;
    const bool boulevard = r.s.kind <= StreetClass::Secondary;
    double half = r.s.width * .5, shoulder = half - carriageway(r.s);
    double y = half - std::max(0., shoulder - .72);
    double extent = end - begin - 12.;
    int count = std::max(1, int(std::round(extent / (boulevard ? 13. : 18.))));
    for (double sign : {-1., 1.}) {
      for (int j = 0; j < count; ++j) {
        auto seed = derive(r.s.id, 3112, 2 * j + (sign > 0.));
        auto x =
            begin + 6. + extent * (j + .34 + .29 * sample(seed, 1)) / count;
        auto root = r.at(x, y * sign, curb);
        bool close = near(Point(root));
        bool light = (j + (sign > 0.)) % 3 == 0;
        if (!close && (light || (!boulevard && seed % 3 != 0)))
          continue;
        if (std::ranges::any_of(entrances, [&](auto &entry) {
              return entry.first == id &&
                     std::abs(glm::dot(entry.second - r.a.point, r.dir) - x) <
                         2.2;
            }))
          continue;
        if (light) {
          lamp(root, -sign * r.normal, boulevard ? 8.6 : 5.7);
        } else {
          if (close && shoulder > 1.3)
            face(r.at(x - .62, y * sign - .55, curb + .012),
                 r.at(x + .62, y * sign - .55, curb + .012),
                 r.at(x + .62, y * sign + .55, curb + .012),
                 r.at(x - .62, y * sign + .55, curb + .012), {.137, .1, .069});
          tree(root, seed,
               (boulevard ? 7.6 : 5.4) * (.85 + .39 * sample(seed, 2)), close);
        }
      }
    }
  }
  void deck(unsigned id, const Road &r, double begin, double end) {
    auto &s = r.s;
    auto half = s.width * .5;
    bool bridge = s.crossing == Crossing::RiverBridge;
    double depth = s.kind == StreetClass::Ramp ? .78 : 1.32;
    // Keep fascia and soffit continuous across side exits. Only the
    // barrier above the carriageway opens. A bridge carries a footway.
    face(r.at(begin, half, -depth), r.at(end, half, -depth),
         r.at(end, -half, -depth), r.at(begin, -half, -depth), cement * .61f);
    for (double sign : {-1., 1.}) {
      double a = sign < 0 ? begin : end, b = sign < 0 ? end : begin;
      auto x = r.at(a, sign * half), y = r.at(b, sign * half);
      auto u = r.at(a, sign * (half - parapet)),
           v = r.at(b, sign * (half - parapet));
      bool separate =
          !bridge || near(.5 * (r.a.point + r.b.point), .5 * r.length);
      if (separate)
        face(x - depth * up, y - depth * up, y, x, cement * .78f);
      auto barrier = [&](double first, double last) {
        if (last - first < .01)
          return;
        auto at = [&](double d, double dy) {
          return r.at(d, sign * (half - dy));
        };
        auto i = sign < 0 ? first : last, j = sign < 0 ? last : first;
        auto outsideA = at(i, 0.), outsideB = at(j, 0.);
        auto insideA = at(i, parapet), insideB = at(j, parapet);
        auto h = 1.04 * up;
        auto bottom = separate ? D{} : -depth * up;
        face(outsideA + bottom, outsideB + bottom, outsideB + h, outsideA + h,
             cement);
        face(insideB, insideA, insideA + h, insideB + h, cement);
        face(outsideA + h, outsideB + h, insideB + h, insideA + h, paving);
      };
      auto opening = interchanges.openings.find(id);
      if (opening != interchanges.openings.end() &&
          sign == opening->second.sign) {
        barrier(begin, opening->second.low);
        barrier(opening->second.high, end);
      } else
        barrier(begin, end);
      if (bridge) {
        auto w = carriageway(s);
        auto i = r.at(a, sign * w), j = r.at(b, sign * w);
        face(i + curb * up, u + curb * up, v + curb * up, j + curb * up,
             paving);
        face(j, i, i + curb * up, j + curb * up, cement);
      } else {
        face(x, y, v, u, asphalt);
      }
    }

    // Elevated expressways follow the distributor median. Set their columns
    // back from the ends to keep all ground-level cross streets unobstructed.
    // Count stations from the bank. The global street offset changes
    // whenever the city grows, whereas this bridge's chain is stable.
    int piers = std::max(1, int(std::round(r.length / 43.)));
    if (bridge) {
      auto first = id;
      while (first && p.streets[first - 1].crossing == Crossing::RiverBridge &&
             p.streets[first - 1].b == p.streets[first].a)
        --first;
      piers = (id - first) % 6 == 3;
    }
    for (int k = 0; k < piers; ++k) {
      auto x = std::lerp(begin, end, (k + .5) / piers);
      auto at = r.at(x, 0., -depth);
      auto foot = bridge ? planet::sample(p.world, p.up(Point(at))).height - 2.5
                         : terrain(p, s.cell, Point(at)) - .25;
      if (at.z - foot < 2.)
        continue;
      auto width = std::min(.43 * s.width, 3.5);
      box(at - .48 * up, r.dir, 2.7, .79 * s.width, 1., cement);
      box(at - .5 * (at.z - foot + .9) * up, r.dir, 1.82, width,
          at.z - foot - .9, cement * .89f);
    }
  }

  void street(unsigned id, const Junctions &nodes, const Trims &trims) {
    Road r(p, id);
    interchanges.fit(r, id);
    auto &s = r.s;
    for (auto node : {s.a, s.b}) {
      auto it = nodes.find(node);
      if (it != nodes.end() && it->second.owner == id)
        junction(node, it->second);
    }
    auto it = trims.find(id);
    auto trim = it == trims.end() ? Trim{} : it->second;
    auto begin = trim.begin, end = r.length - trim.end;
    if (end <= begin + .01)
      return;
    auto half = s.width * .5, w = carriageway(s);
    for (double sign : {-1., 1.}) {
      double a = sign > 0 ? begin : end, b = sign > 0 ? end : begin;
      auto x = r.at(a, sign * w), y = r.at(b, sign * w);
      face(r.at(a, 0.), r.at(b, 0.), y, x, asphalt);
      if (s.crossing == Crossing::Surface)
        sidewalk(x, y, r.at(a, sign * half), r.at(b, sign * half));
    }
    lines(r, begin, end, trim.crossA, trim.crossB);
    if (s.crossing == Crossing::Surface)
      avenue(id, r, begin, end);
    else
      deck(id, r, begin, end);
  }

  D parkPoint(Point point, double z) const {
    return {point, ground(p.cells[page.cell], point) + z};
  }
  void court(const Quad &q) {
    auto center = (q[0] + q[1] + q[2] + q[3]) * .25;
    auto axis = glm::normalize(q[1] - q[0] + q[2] - q[3]);
    if (glm::length(q[3] - q[0]) > glm::length(q[1] - q[0]))
      axis = left(axis);
    auto across = left(axis);
    // Fit an orthogonal pitch inside all four half planes, even when a street
    // turns across the block. Small sites get a reduced playing surface.
    double l = 52.5;
    for (unsigned i = 0; i < 4; ++i) {
      auto n = left(glm::normalize(q[(i + 1) % 4] - q[i]));
      l = std::min(l, .89 * glm::dot(n, center - q[i]) /
                          (std::abs(glm::dot(n, axis)) +
                           .65 * std::abs(glm::dot(n, across))));
    }
    auto w = .65 * l;
    auto pt = [&](Point uv, double z = .15) {
      return parkPoint(center + axis * uv.x + across * uv.y, z);
    };
    auto line = [&](Point a, Point b) {
      auto pad = left(glm::normalize(b - a)) * .115;
      face(pt(a - pad), pt(b - pad), pt(b + pad), pt(a + pad), white);
    };
    for (int i = 0; i < 10; ++i) {
      auto a = l * (.2 * i - 1.), b = a + .2 * l;
      face(pt({a, -w}, .113), pt({b, -w}, .113), pt({b, w}, .113),
           pt({a, w}, .113), V{.086, .285, .111} * (i % 2 ? 1.f : .86f));
    }
    for (double sign : {-1., 1.}) {
      line({-l, sign * w}, {l, sign * w});
      double x = l * sign, y = .56 * w;
      line({x, -w}, {x, w});
      line({x, -y}, {.7 * x, -y});
      line({.7 * x, -y}, {.7 * x, y});
      line({.7 * x, y}, {x, y});
      if (near(Point(pt({x, 0.})))) {
        double span = std::min(7.32, .52 * w);
        auto top = std::max(pt({x, span * .5}).z, pt({x, -span * .5}).z) + 2.44;
        for (double side : {-1., 1.}) {
          auto root = pt({x, span * side * .5});
          box(root + up * ((top - root.z) * .5), axis, .128, .128, top - root.z,
              white);
        }
        box({Point(pt({x, 0.})), top}, axis, .128, span + .128, .128, white);
      }
    }
    line({0., -w}, {0., w});
    Point prev{l * .175, 0.};
    for (unsigned i = 1; i <= 24; ++i) {
      double angle = i * std::numbers::pi / 12.;
      auto next = Point{std::cos(angle), std::sin(angle)} * (l * .175);
      line(prev, next);
      prev = next;
    }
  }

  void space(const Block &block) {
    auto outline = p.outline(block);
    std::array<double, 4> inset;
    for (unsigned i = 0; i < 4; ++i) {
      auto a = outline[i], n = left(glm::normalize(outline[(i + 1) % 4] - a));
      double d = std::min(glm::dot(n, outline[(i + 2) % 4] - a),
                          glm::dot(n, outline[(i + 3) % 4] - a));
      inset[i] = (block.halfWidth[i] + .16) / d;
    }
    auto xy = [&](double u, double v) {
      auto x = std::lerp(inset[3], 1. - inset[1], u);
      auto y = std::lerp(inset[0], 1. - inset[2], v);
      return glm::mix(glm::mix(outline[0], outline[1], x),
                      glm::mix(outline[3], outline[2], x), y);
    };
    auto tile = [&](double u0, double v0, double u1, double v1, double h,
                    V color) {
      face(parkPoint(xy(u0, v0), h), parkPoint(xy(u1, v0), h),
           parkPoint(xy(u1, v1), h), parkPoint(xy(u0, v1), h), color);
    };
    bool plaza = block.space == Space::Plaza;
    bool sports = block.space == Space::Sports;
    bool promenade = block.space == Space::WaterfrontPark ||
                     block.space == Space::GreenCorridor;
    auto width = glm::distance(xy(0, .5), xy(1, .5));
    auto depth = glm::distance(xy(.5, 0), xy(.5, 1));
    int step = int(std::ceil(std::max(width, depth) / 60.));
    for (int i = 0; i < step; ++i)
      for (int j = 0; j < step; ++j) {
        V color = sports  ? V{.404, .145, .078}
                  : plaza ? paving
                          : V{.13, .246, .079};
        double unit = 1. / step;
        tile(i * unit, j * unit, (i + 1) * unit, (j + 1) * unit, .071,
             color * ((i + j) % 2 ? .965f : 1.f));
      }
    if (sports) {
      court({xy(0, 0), xy(1, 0), xy(1, 1), xy(0, 1)});
      return;
    }
    // Paths meet the surrounding sidewalks. The two arms stop at a common
    // apron rather than drawing overlapping coplanar strips.
    double dx = (promenade ? 3. : 1.9) / width,
           dy = (promenade ? 3. : 1.9) / depth;
    auto path = plaza ? V{.285, .278, .25} : V{.534, .452, .326};
    tile(0, .5 - dy, 1, .5 + dy, .114, path);
    tile(.5 - dx, 0, .5 + dx, .5 - dy, .114, path);
    tile(.5 - dx, .5 + dy, .5 + dx, 1, .114, path);
    if (plaza) {
      for (double d : {.12, .88}) {
        tile(0, d - .005, 1, d + .005, .108, cement);
        tile(d - .005, 0, d + .005, 1, .122, cement);
      }
      tile(.36, .36, .64, .64, .129, cement);
      tile(.38, .38, .62, .62, .149, paving * 1.2f);
    }
    int columns = std::clamp(int(width / 14.), 4, 10);
    int rows = std::clamp(int(depth / 14.), 4, 10);
    auto along = glm::normalize(xy(1, .5) - xy(0, .5));
    for (int i = 0; i < columns; ++i)
      for (int j = 0; j < rows; ++j) {
        auto id = derive(block.id, 3113, 16 * i + j);
        if (plaza && i && j && i + 1 < columns && j + 1 < rows)
          continue;
        auto u = (i + .5 + (plaza ? 0. : .68 * (sample(id, 1) - .5))) / columns;
        auto v = (j + .5 + (plaza ? 0. : .68 * (sample(id, 2) - .5))) / rows;
        if (std::abs(u - .5) < dx + .02 || std::abs(v - .5) < dy + .02)
          continue;
        auto point = xy(u, v);
        bool detailed = near(point);
        if (!detailed && id % 3 != 0)
          continue;
        if (detailed && plaza)
          box(parkPoint(point, .31), along, 2.3, 2.3, .48, cement);
        tree(parkPoint(point, .065), id,
             (plaza ? 6. : 7.4) * (1. + .49 * sample(id, 3)), detailed);
      }
    for (double f : {.22, .78}) {
      auto point = xy(f, .5 + dy + 1. / depth);
      if (!near(point))
        continue;
      auto q = parkPoint(point, .076);
      for (double sign : {1., -1.})
        box(q + D(along * (.72 * sign), .21), along, .13, .47, .44, steel);
      box(q + .46 * up, along, 2., .56, .095, timber);
      box(q + D(left(along) * .25, .704), along, 2., .085, .48, timber);
      lamp(parkPoint(xy(f, .5 - dy - .9 / depth), .065), left(along), 4.25);
    }
  }
};
} // namespace

void streetscape(Mesh &mesh, const Plan &p, const Page &page,
                 std::span<const unsigned> streets, Point focus,
                 double detailRadius) {
  Interchanges interchanges(p, streets);
  Scene scene{{mesh}, p, page, focus, detailRadius, interchanges, {}};
  scene.protectEntrances();
  Trims trims;
  auto nodes = junctions(p, page.cell, streets, trims);
  for (auto id : streets)
    scene.street(id, nodes, trims);
  for (auto &b : p.blocksOf(page.cell))
    if (b.space != Space::None)
      scene.space(b);
}
} // namespace omg::city::metro
