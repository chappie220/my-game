#include "game/runtime/metro_streetscape.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>
#include <unordered_map>

namespace omg::city::metro {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
constexpr D up{0, 0, 1};
constexpr double asphaltHeight = .16, curb = .13, parapet = .38;
constexpr V paving{.49, .465, .41}, white{.88, .86, .75},
    yellow{.95, .58, .076}, cement{.39, .39, .36}, steel{.107, .127, .132},
    timber{.225, .122, .065};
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
  // Two shared rings define tapered bark, branches and tubular street metal.
  // Use a perpendicular local frame even on a nearly horizontal limb.
  void taper(D a, D b, double bottom, double top, V color, unsigned sides = 6) {
    auto axis = glm::normalize(b - a);
    auto u = glm::normalize(
        glm::cross(axis, std::abs(axis.x) < .8 ? D(1, 0, 0) : D(0, 1, 0)));
    auto v = glm::cross(axis, u);
    auto first = unsigned(m.vertices.size());
    for (unsigned i = 0; i < sides; ++i) {
      auto angle = 2. * std::numbers::pi * i / sides;
      auto n = u * std::cos(angle) + v * std::sin(angle);
      vertex(a + n * bottom, n, axis, color * .81f);
      vertex(b + n * top, n, axis, color);
    }
    for (unsigned i = 0; i < sides; ++i) {
      unsigned p = first + 2 * i, q = first + 2 * ((i + 1) % sides);
      m.indices.insert(m.indices.end(), {p, q, q + 1, p, q + 1, p + 1});
    }
  }
  // A terminal shoot carries small, irregular groups of leaves. Golden-angle
  // placement spreads the clusters over the branch tip without a radial grid.
  void shoot(D center, double width, double vertical, Id seed, V color,
             unsigned sprays) {
    if (sprays > 12) {
      for (unsigned i = 0; i < 4; ++i) {
        auto key = derive(seed, 3117, i);
        auto angle = i * 1.57 + sample(key, 1);
        auto axis = D(std::cos(angle), std::sin(angle), sample(key, 2) - .5);
        crown(center + axis * width * .342, width * .32, vertical * .414, key,
              color * .741f, 4);
      }
    } else
      crown(center, width * .65, vertical * .62, seed, color * .76f, 5);
    constexpr double turn = 2.399963229728653;
    for (unsigned j = 0; j < sprays; ++j) {
      auto key = derive(seed, 3114, j);
      double h = 2. * (j + .1 + .8 * sample(key, 1)) / sprays - 1.;
      double theta = turn * j + 6.28 * sample(seed, 1);
      auto hdir = D(std::cos(theta), std::sin(theta), 0.);
      auto outward = hdir * std::sqrt(1. - h * h) + up * h;
      auto drift = .45 + .59 * sample(key, 2);
      auto root = center + drift * D(Point(outward) * width, vertical * h);
      auto n =
          glm::normalize(outward * .73 + up * (.25 + .44 * sample(key, 3)));
      auto u = glm::cross(up, hdir), v = glm::cross(n, u);
      auto shade = float(.94 + .235 * h + .49 * sample(key, 4));
      auto hue =
          glm::mix(color, V{.36, .47, .059}, float(.47 * sample(key, 5)));
      auto tint = hue * shade;
      auto first = unsigned(m.vertices.size());
      vertex(root, n, u, tint * .65f);
      double radius =
          width * (sprays > 18 ? .257 : .42) * (.83 + .41 * sample(key, 6));
      double start = sample(key, 7) * 6.28;
      for (unsigned k = 0; k < 6; ++k) {
        double a =
            start + std::numbers::pi / 3. * (k + .24 * sample(key, 8 + k));
        auto dir = u * std::cos(a) + v * std::sin(a);
        double span =
            radius * (k % 2 ? .58 : 1.0) * (.78 + .55 * sample(key, 20 + k));
        auto tip = root + span * (dir - .26 * up);
        auto norm = glm::normalize(n + dir * (.09 + .22 * sample(key, 30 + k)));
        auto tangent = glm::normalize(glm::cross(norm, dir));
        vertex(tip, norm, tangent,
               tint * float(.76 + .69 * sample(key, 40 + k)));
      }
      for (unsigned k = 0; k < 6; ++k)
        m.indices.insert(m.indices.end(),
                         {first, first + 1 + k, first + 1 + (k + 1) % 6});
    }
  }
  struct Plant {
    D root;
    Id id;
    double size, distance;
    unsigned detail{};
  };
  void grow(const Plant &plant, double spread) {
    auto &[base, id, size, distance, detail] = plant;
    constexpr std::array colors{V{.084, .213, .038}, V{.176, .285, .059},
                                V{.104, .227, .087}, V{.171, .315, .057},
                                V{.046, .162, .052}};
    auto color = colors[id % colors.size()];
    auto radius = size * (.297 + .084 * sample(id, 0)) * spread;
    auto bark = glm::mix(V{.137, .093, .061}, V{.301, .246, .183},
                         float(sample(id, 3)));
    auto phase = 6.28 * sample(id, 5);
    auto radial = [](double a) { return D(std::cos(a), std::sin(a), 0.); };
    auto lean = radial(phase) * size * (.011 + .023 * sample(id, 6));
    auto foot = base - up * .046;
    auto fork = base + lean + up * (size * (.296 + .064 * sample(id, 7)));
    if (!detail) {
      taper(foot, fork + size * .28 * up, size * .026, size * .013, bark, 3);
      crown(base + up * (size * .708), radius, size * .328, id, color, 5);
      return;
    }
    unsigned rings = detail > 2 ? 8 : 4;
    auto knuckle = base + size * .137 * up + lean * .76 +
                   radial(phase + 1.8) * (.012 * size);
    auto girth = size * (.017 + .006 * sample(id, 8));
    taper(foot, knuckle + .014 * size * up, girth * 1.29, girth, bark, rings);
    taper(knuckle - .012 * size * up, fork, girth, girth * .71, bark, rings);
    if (detail > 2)
      for (unsigned i = 0; i < 4; ++i) {
        auto toe = foot + girth * 2.35 * radial(phase + 1.57 * i);
        taper(toe, glm::mix(base, knuckle, .35), girth * .45, girth * .69,
              bark * .82f, 4);
      }
    auto leader = fork + up * size * .213 + radial(phase - 1.4) * (.024 * size);
    if (detail > 1)
      taper(fork - .012 * size * up, leader, girth * .73, girth * .37, bark, 5);
    unsigned limbs = detail > 2 ? 6 : detail == 2 ? 5 : 3;
    unsigned tips = detail >= 4 ? 3 : detail >= 2 ? 2 : 1;
    for (unsigned i = 0; i < limbs; ++i) {
      auto branch = derive(id, 3115, i);
      double t = double(i) / limbs;
      auto dir = radial(phase + 2.39996 * i + .42 * sample(branch, 1));
      auto start = glm::mix(fork, leader, detail > 1 ? .91 * t : 0.) -
                   size * .038 * up * sample(branch, 2);
      auto bend = start +
                  dir * radius * (.31 + .146 * sample(branch, 3) - .16 * t) +
                  radial(phase - 1.2 + i) * (.035 * size) +
                  up * size * (.091 + .041 * t + .056 * sample(branch, 4));
      auto end = base + lean +
                 dir * radius * (.681 + .131 * sample(branch, 5) - .32 * t) +
                 up * size * (.577 + .236 * t + .067 * sample(branch, 6));
      taper(start, detail == 1 ? end : bend, girth * .63, girth * .39, bark,
            detail > 2 ? 5 : 3);
      if (detail > 1)
        taper(glm::mix(start, bend, .94), end, girth * .4, girth * .18, bark,
              4);
      if (detail == 1) {
        crown(end, radius * .72, size * .221, branch, color, 4);
        continue;
      }
      for (unsigned j = 0; j < tips; ++j) {
        auto twig = derive(branch, 3116, j);
        auto toward =
            radial(phase + 2.39 * i + 2.09 * j + .65 * sample(twig, 1));
        auto point = end + radius * toward * (.26 + .115 * sample(twig, 2)) +
                     up * size * (.105 * sample(twig, 3) - .016);
        auto joint = glm::mix(bend, end, .43 + .2 * sample(twig, 4));
        taper(joint, point, girth * .27, girth * .09, bark, 3);
        auto tint = color * float(.72 + .38 * t + .32 * sample(twig, 5));
        auto width =
            radius * (detail == 2 ? .58 : .425) * (.87 + .28 * sample(twig, 6));
        shoot(point, width, width * (.67 + .28 * sample(twig, 7)), twig, tint,
              detail == 4   ? 52
              : detail == 3 ? 15
                            : 5);
      }
    }
  }
  void lamp(D base, Point toward, double h) {
    auto metal = V{.205, .23, .234};
    auto at = [&](double d, double z) { return base + D(toward * d, z); };
    taper(at(0., -.02), at(0., .52), .163, .135, steel);
    taper(at(0., .48), at(0., .58), .148, .102, metal);
    taper(at(0., .55), at(0., h - .92), .108, .071, steel);
    taper(at(0., h - .95), at(.21, h - .43), .074, .069, steel);
    taper(at(.19, h - .46), at(.73, h - .09), .071, .063, steel);
    taper(at(.71, h - .11), at(1.71, h), .065, .057, steel);
    box(at(1.89, h), toward, 1.02, .382, .138, metal);
    box(at(1.93, h - .08), toward, .836, .323, .047, white);
  }
};

// Urban cross sections reserve a real width for pedestrians on each edge.
double carriageway(const Street &s) {
  double half = s.width * .5;
  if (s.farmTrack)
    return half - .64;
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
                   ? pavement(p, s.cell, pos)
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
  std::vector<Plant> plants;
  void tree(D base, Id id, double height, bool close) {
    double distance = close ? glm::distance(Point(base), focus)
                            : std::numeric_limits<double>::infinity();
    plants.push_back({base, id, height, distance});
  }
  void forest(size_t first) {
    // First protect the silhouettes and branches, then spend the rest
    // on terminal shoots by distance. Each bound includes trunk and roots.
    constexpr std::array<size_t, 5> cost{18, 64, 640, 2050, 7750};
    constexpr size_t limit = 136000;
    auto used = m.vertices.size() - first + plants.size() * cost[0];
    if (radius > 0.) {
      std::ranges::sort(plants, [](auto &a, auto &b) {
        return std::tie(a.distance, a.id) < std::tie(b.distance, b.id);
      });
      for (auto &plant : plants) {
        if (!std::isfinite(plant.distance) || used + cost[1] - cost[0] > limit)
          break;
        used += cost[1] - cost[0];
        plant.detail = 1;
      }
      for (auto &plant : plants) {
        if (!plant.detail || plant.distance > 124.)
          break;
        auto tier = plant.distance < 46. ? 4u : plant.distance < 82. ? 3u : 2u;
        while (tier > 1 && used + cost[tier] - cost[1] > limit)
          --tier;
        used += cost[tier] - cost[1];
        plant.detail = tier;
      }
      // Budgeted close pages hold many small sprays. Avoid repeated growth
      // and copying of the entire vertex array in their worker jobs.
      const auto vertices = first + used;
      m.indices.reserve(m.indices.size() + 3 * (vertices - m.vertices.size()));
      m.vertices.reserve(vertices);
    }
    auto &climate = p.region.features;
    auto warmth = std::clamp((climate.temperature - 283.) / 14., 0., 1.);
    auto spread = .875 + .125 * p.policy.architecture.shade +
                  .09 * climate.moisture + .04 * warmth;
    for (auto &plant : plants)
      grow(plant, spread);
  }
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
  // Junction ownership also governs signal geometry. Tint the glass of the
  // three lenses. Switching phases belongs to a future traffic controller.
  void signal(const Arm &arm, bool priority) {
    Road road(p, arm.road);
    auto &s = road.s;
    if (s.crossing != Crossing::Surface || !p.cells[s.cell].built())
      return;
    double sense = arm.forward ? 1. : -1.;
    double width = carriageway(s);
    bool mast = width > 5.4;
    double x = arm.forward ? arm.cut + .28 : road.length - arm.cut - .28;
    auto foot = road.at(
        x, sense * (width + std::min(.58, s.width * .25 - .5 * width)), curb);
    auto into = -left(arm.dir);
    auto at = [&](double y, double z) { return foot + D(into * y, z); };
    auto metal = V{.236, .266, .281};
    auto dark = V{.024, .028, .03};
    double h = mast ? 7.05 : 3.55;
    taper(foot - .06 * up, at(0., .53), .19, .14, steel);
    taper(at(0., .48), at(0., h + .16), .122, .085, metal);
    if (mast) {
      taper(at(0., h), at(width - .38, h), .131, .079, metal);
      taper(at(0., h - .86), at(width * .27, h), .054, .054, steel, 4);
    }
    unsigned heads = mast && width > 8. ? 2 : 1;
    for (unsigned k = 0; k < heads; ++k) {
      double offset = mast ? width * (heads == 1 ? .55 : k ? .82 : .256) : 0.;
      auto center = at(offset, h - .774) + D(arm.dir * .23, 0.);
      box(center, arm.dir, .37, .594, 1.51, dark);
      for (unsigned i = 0; i < 3; ++i) {
        auto lens = center + D(arm.dir * .19, .463 * (1. - i));
        constexpr std::array glass{V{.88, .042, .009}, V{.35, .135, .011},
                                   V{.009, .39, .16}};
        auto color = glass[i] * (i == (priority ? 2u : 0u) ? 1.f : .145f);
        auto shade = lens + D(arm.dir * .101, .21);
        box(shade, arm.dir, .22, .479, .047, dark);
        auto circle = [&](unsigned j) {
          double a = j * std::numbers::pi / 4.;
          return lens + D(left(arm.dir) * std::cos(a), std::sin(a)) * .203;
        };
        for (unsigned j = 0; j < 8; ++j)
          face(lens, circle(j), circle(j + 1), circle(j + 1), color);
      }
    }
  }
  void junction(unsigned node, const Junction &j) {
    if (j.arms.size() < 2)
      return;
    auto &n = p.nodes[node];
    if (j.arms.size() > 2 && near(n.point)) {
      auto &main = *std::ranges::min_element(j.arms, {}, [&](auto &arm) {
        auto &s = p.streets[arm.road];
        return std::tuple{s.kind, -s.width, s.id};
      });
      if (p.streets[main.road].kind <= StreetClass::Secondary)
        for (auto &arm : j.arms)
          signal(arm, std::abs(glm::dot(arm.dir, main.dir)) > .81);
    }
    D center{n.point, n.elevation + asphaltHeight};
    struct Edge {
      D inner, outer;
      bool unpaved{};
    };
    auto edge = [&](const Arm &arm, double side) {
      Road r(p, arm.road);
      auto x = arm.cut;
      if (!arm.forward) {
        x = r.length - x;
        side = -side;
      }
      return Edge{r.at(x, side * carriageway(r.s)),
                  r.at(x, side * .5 * r.s.width), r.s.farmTrack};
    };
    auto join = [&](Edge a, Edge b) {
      face(center, a.inner, b.inner, b.inner,
           a.unpaved && b.unpaved ? gravel : asphalt);
      if (a.unpaved || b.unpaved)
        face(b.inner, a.inner, a.outer, b.outer, gravel * .7f);
      else
        sidewalk(b.inner, a.inner, b.outer, a.outer);
    };
    for (unsigned k = 0; k < j.arms.size(); ++k) {
      auto &a = j.arms[k], &b = j.arms[(k + 1) % j.arms.size()];
      auto rightEdge = edge(a, -1), from = edge(a, 1), to = edge(b, -1);
      face(center, rightEdge.inner, from.inner, from.inner,
           from.unpaved ? gravel : asphalt);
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
          return D(point, pavement(p, n.cell, point) + asphaltHeight);
        };
        auto &s = p.streets[a.road], &t = p.streets[b.road];
        Edge mid{midpoint(.5 * (carriageway(s) + carriageway(t))),
                 midpoint(.25 * (s.width + t.width)),
                 s.farmTrack || t.farmTrack};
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

  void streetside(const Road &r, double begin, double end) {
    if (!p.cells[r.s.cell].built() ||
        !near(.5 * (r.a.point + r.b.point), .5 * r.length))
      return;
    auto half = r.s.width * .5;
    auto edge = carriageway(r.s);
    auto length = end - begin;
    bool broad = half - edge > 2.1;
    for (double sign : {-1., 1.}) {
      auto band = [&](double x0, double x1, double y0, double y1, double z,
                      V color) {
        face(r.at(x0, y0 * sign, z), r.at(x1, y0 * sign, z),
             r.at(x1, y1 * sign, z), r.at(x0, y1 * sign, z), color);
      };
      auto stripe = [&](double x0, double x1, double y0, double y1, double z,
                        V color) {
        band(x0, x1, sign < 0 ? y1 : y0, sign < 0 ? y0 : y1, z, color);
      };
      stripe(begin, end, edge, edge + .215, curb + .008, V{.53, .524, .478});
      stripe(begin, end, edge + .215, edge + .248, curb + .009, cement * .53f);
      if (broad) {
        stripe(begin, end, half - .91, half - .54, curb + .017,
               V{.706, .417, .097});
        for (double y : {.61, .72, .83})
          stripe(begin, end, half - y, half - y + .036, curb + .025,
                 V{.858, .598, .151});
      }
      if (glm::distance(Point(r.at(.5 * (begin + end), 0.)), focus) >
          106. + length * .5)
        continue;
      int count = std::max(1, int(std::round(length / 1.42)));
      for (int k = 1; k < count; ++k) {
        auto x = std::lerp(begin, end, double(k) / count);
        if (glm::distance(Point(r.at(x, sign * edge)), focus) > 106.)
          continue;
        stripe(x - .013, x + .013, edge, half, curb + .012, cement * .59f);
        if (k % 17 != 0)
          continue;
        stripe(x - .46, x + .46, edge - .384, edge - .061, .012, steel * .53f);
        for (int j = -4; j <= 4; ++j) {
          auto slot = x + j * .09;
          stripe(slot - .018, slot + .018, edge - .355, edge - .082, .018,
                 steel * 1.59f);
        }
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
                         : pavement(p, s.cell, Point(at)) - .25;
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
    if (s.farmTrack) {
      // Two compacted wheel paths drain onto a permeable shoulder. Do not
      // place urban sidewalks, markings, signals or lighting in a field.
      for (double sign : {-1., 1.}) {
        double a = sign > 0. ? begin : end, b = sign > 0. ? end : begin;
        auto strip = [&](double u, double v, V color) {
          face(r.at(a, sign * u), r.at(b, sign * u), r.at(b, sign * v),
               r.at(a, sign * v), color);
        };
        strip(0., .73, gravel * .84f);
        strip(.73, 1.34, gravel * 1.14f);
        strip(1.34, w, gravel);
        strip(w, half, gravel * .7f);
      }
      return;
    }
    for (double sign : {-1., 1.}) {
      double a = sign > 0 ? begin : end, b = sign > 0 ? end : begin;
      auto x = r.at(a, sign * w), y = r.at(b, sign * w);
      face(r.at(a, 0.), r.at(b, 0.), y, x, asphalt);
      if (s.crossing == Crossing::Surface)
        sidewalk(x, y, r.at(a, sign * half), r.at(b, sign * half));
    }
    lines(r, begin, end, trim.crossA, trim.crossB);
    if (s.crossing == Crossing::Surface) {
      streetside(r, begin, end);
      avenue(id, r, begin, end);
    } else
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
  auto first = mesh.vertices.size();
  Scene scene{{mesh}, p, page, focus, detailRadius, interchanges, {}, {}};
  scene.protectEntrances();
  Trims trims;
  auto nodes = junctions(p, page.cell, streets, trims);
  for (auto id : streets)
    scene.street(id, nodes, trims);
  for (auto &b : p.blocksOf(page.cell))
    if (b.space != Space::None)
      scene.space(b);
  scene.forest(first);
}
} // namespace omg::city::metro
