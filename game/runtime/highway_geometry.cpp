#include "game/runtime/city_maps.hpp"
#include "game/runtime/highway_slice.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <numbers>

namespace omg::planet {
namespace {
using D = glm::dvec3;
using P = glm::dvec2;
using V = glm::vec3;
using city::Crossing;
using city::HighwayStation;

// A common right-handed frame for every profile in a station, including
// end sections shared by independently cooked adjacent pages.
struct Section {
  D p, x, z;
  double w, d;
  D at(double across, double above) const { return p + x * across + z * above; }
};
Section section(const HighwayStation &n) {
  return {n.position, glm::normalize(glm::cross(n.tangent, n.up)), n.up,
          n.halfWidth, n.distance};
}
Section blend(const Section &a, const Section &b, double t) {
  return {glm::mix(a.p, b.p, t), glm::normalize(glm::mix(a.x, b.x, t)),
          glm::normalize(glm::mix(a.z, b.z, t)), std::lerp(a.w, b.w, t),
          std::lerp(a.d, b.d, t)};
}

struct Finish {
  float tag;
  V tint;
};
constexpr Finish concrete{38, {1.f, .98f, .95f}},
    footing{38, {.69f, .68f, .64f}}, stone{39, {.65f, .70f, .72f}},
    metal{42, {.83f, .87f, .9f}}, curb{35, {.89f, .86f, .8f}},
    liner{38, {1.22f, 1.24f, 1.26f}}, lamp{0, {1.f, .94f, .81f}};

struct Builder {
  const Definition &world;
  const HighwaySlice &line;
  HighwayGeometry out;
  std::vector<unsigned> lighting;
  using Quad = std::array<D, 4>;

  // Collision uses the same winding and diagonal as rendering, but keeps
  // every point in ECEF doubles. The only separate batch is the light glass.
  void emit(const Quad &q, Finish f, const std::array<P, 4> &uv, D tangent,
            double hand, bool solid = true) {
    auto &m = out.mesh;
    auto start = unsigned(m.vertices.size());
    auto n = glm::normalize(glm::cross(q[1] - q[0], q[3] - q[0]));
    auto &indices = f.tag == lamp.tag ? lighting : m.indices;
    for (unsigned i = 0; i < 4; ++i)
      m.vertices.push_back({V(q[i] - out.origin),
                            V(n),
                            f.tint,
                            {1.f, f.tag},
                            glm::vec2(uv[i]),
                            {V(tangent), float(hand)}});
    indices.insert(indices.end(),
                   {start, start + 1, start + 2, start, start + 2, start + 3});
    if (solid) {
      auto &c = out.collision;
      c.push_back({q[0], q[1], q[2], c.size() + 1});
      c.push_back({q[0], q[2], q[3], c.size() + 1});
    }
  }

  void face(D a, D b, D c, D d, Finish f, bool solid = true,
            double along = 0.) {
    D u = glm::normalize(b - a);
    auto v = glm::normalize(glm::cross(glm::cross(u, d - a), u));
    auto uv = [&](D p) {
      return P(glm::dot(p - a, u), along + glm::dot(p - a, v));
    };
    emit({a, b, c, d}, f, {uv(a), uv(b), uv(c), uv(d)}, u, 1., solid);
  }

  void box(Section s, D offset, D size, Finish material, bool solid = true) {
    D y = glm::cross(s.z, s.x);
    auto c = s.at(offset.x, offset.z) + y * offset.y;
    D x = s.x * (size.x * .5), z = s.z * (size.z * .5);
    y *= size.y * .5;
    for (double sign : {-1., 1.}) {
      auto side = [&](D a, D b, D axis) {
        auto p = c + sign * axis;
        b *= sign;
        face(p - a - b, p + a - b, p + a + b, p - a + b, material, solid);
      };
      side(x, y, z);
      side(y, z, x);
      side(z, x, y);
    }
  }

  double ground(D p) const {
    return world.radius + roadSample(world, glm::normalize(p)).height -
           glm::length(p);
  }

  void pavement(const Section &a, const Section &b) {
    double sign = line.uvSign;
    auto chain = [&](const Section &s) { return line.uvOrigin + sign * s.d; };
    // Attribute UV.y carries the full route station. Supply a well
    // conditioned duplicate for raster derivatives over million-metre
    // routes. 1500 m repeats both rotated and unrotated asphalt scans.
    double offset = 1500. * std::floor(std::min(chain(a), chain(b)) / 1500.);
    auto start = out.mesh.vertices.size();
    emit({a.at(-a.w, 0), a.at(a.w, 0), b.at(b.w, 0), b.at(-b.w, 0)}, {45, V(1)},
         {P(-sign * a.w, chain(a)), P(sign * a.w, chain(a)),
          P(sign * b.w, chain(b)), P(-sign * b.w, chain(b))},
         a.x * sign, 1.);
    for (unsigned i = 0; i < 4; ++i) {
      const auto &s = i < 2 ? a : b;
      auto &v = out.mesh.vertices[start + i];
      float fade = line.ramp ? float(glm::smoothstep(5., 14., s.d)) : 1.f;
      v.albedo = {float(s.w), float(chain(s) - offset),
                  fade + (line.road == city::Road::Highway ? 2.f : 0.f)};
      v.metalRough.x = (i == 1 || i == 2) ? 1.f : -1.f;
      v.tangent = {V(sign * s.x), 1.f};
      // The incoming street already has a junction surface.
      // Keep the shared collision edge, feather the render overlay.
      if (line.ramp && s.d < 14.)
        v.position += V(s.z * (.002 * (1. - s.d / 14.)));
    }
  }

  // Profile vertices run clockwise when seen looking down the route.
  // A single double-sided Jersey barrier uses a flared foot and narrow
  // steel crown. Outer rails attach to the top of the deck, not its side.
  void rails(const Section &a, const Section &b, Crossing kind) {
    if (line.ramp && a.d < 14.)
      return;
    auto strip = [&](P p, P q, Finish f, double side = 0.,
                     bool collision = true) {
      auto at = [&](const Section &s, P coord) {
        return s.at(side * s.w + coord.x, coord.y);
      };
      face(at(a, p), at(a, q), at(b, q), at(b, p), f, collision, a.d);
    };
    if (line.road == city::Road::Highway) {
      strip({-.38, 0}, {-.38, .37}, footing);
      strip({-.38, .37}, {-.16, .52}, concrete);
      strip({-.16, .52}, {-.13, .96}, concrete);
      strip({-.13, .96}, {.13, .96}, metal);
      strip({.13, .96}, {.16, .52}, concrete);
      strip({.16, .52}, {.38, .37}, concrete);
      strip({.38, .37}, {.38, 0}, footing);
    }
    for (double sign : {-1., 1.}) {
      auto edge = [&](P p, P q, Finish f) {
        p.x *= sign;
        q.x *= sign;
        if (sign < 0.)
          std::swap(p, q);
        strip(p, q, f, sign);
      };
      if (kind == Crossing::Tunnel) {
        edge({-1., 0}, {-1., .22}, curb);
        edge({-1., .22}, {0, .22}, stone);
      } else {
        edge({-.55, 0}, {-.55, .37}, footing);
        edge({-.55, .37}, {-.33, .62}, concrete);
        edge({-.33, .62}, {-.30, .93}, concrete);
        edge({-.30, .93}, {0, .93}, metal);
        edge({0, .93}, {0, 0}, concrete);
      }
    }
  }

  void slope(const Section &a, const Section &b) {
    for (double sign : {-1., 1.}) {
      D p = a.at(sign * a.w, 0.), q = b.at(sign * b.w, 0.);
      auto toe = [&](const Section &s) {
        auto side = s.at(sign * (s.w + 3.), 0.);
        return side + s.z * std::min(-1., ground(side) - 1.25);
      };
      // Foundation wall and sloping weathered stone apron on both sides.
      auto lo = a.at(sign * a.w, -.32), hi = b.at(sign * b.w, -.32);
      auto l = toe(a), r = toe(b);
      if (sign > 0.) {
        face(p, lo, hi, q, footing, true, a.d);
        face(lo, l, r, hi, stone, true, a.d);
      } else {
        face(lo, p, q, hi, footing, true, a.d);
        face(l, lo, hi, r, stone, true, a.d);
      }
    }
  }

  void bridge(const Section &a, const Section &b) {
    // Box girder: cantilever soffits, tapered webs and closed bottom slab.
    auto cross = [](const Section &s) {
      double w = s.w;
      return std::array{s.at(w, 0.),           s.at(w, -.50),
                        s.at(.72 * w, -.66),   s.at(.60 * w, -city::girderDepth),
                        s.at(-.60 * w, -city::girderDepth), s.at(-.72 * w, -.66),
                        s.at(-w, -.50),        s.at(-w, 0.)};
    };
    auto left = cross(a), right = cross(b);
    for (unsigned j = 1; j < left.size(); ++j)
      face(left[j - 1], left[j], right[j], right[j - 1],
           j == 4 ? footing : concrete, true, a.d);
  }

  void support(const Section &s, bool end) {
    // Sample each outside corner so the entire pad reaches below the bank.
    D y = glm::cross(s.z, s.x);
    double radius = end ? s.w + .35 : s.w * .48;
    double floor = -3.8;
    for (double x : {-radius, 0., radius})
      for (double d : {-2., 2.})
        floor = std::min(floor, ground(s.at(x, 0.) + d * y) - 1.5);
    box(s, {0., 0., floor + .45}, {2. * radius, 4., .90}, footing);
    if (end) {
      box(s, {0., 0., .5 * (floor - .40)}, {2. * s.w, 2.8, -.40 - floor},
          concrete);
    } else {
      double bottom = floor + .88;
      for (double sign : {-1., 1.})
        box(s, {sign * radius * .58, 0., (bottom - 2.65) * .5},
            {1.65, 2.2, -2.65 - bottom}, concrete);
      box(s, {0., 0., -2.54}, {s.w * 1.16, 3., .94}, footing);
    }
  }

  void spans(unsigned i, const Section &a, const Section &b) {
    auto &nodes = line.nodes;
    if (!i || nodes[i].incoming != nodes[i + 1].incoming)
      support(a, true);
    if (i + 2 == nodes.size() || nodes[i + 2].incoming != nodes[i + 1].incoming)
      support(b, true);
    // Each interior pier is owned by the half-open station interval
    // [a,b), including a pier exactly on a shared page boundary.
    if (line.ramp) {
      unsigned start = i;
      while (start > 0 && nodes[start].incoming == nodes[i + 1].incoming)
        --start;
      double d0 = nodes[start].distance;
      for (double d = d0 + 85. * (1. + std::floor((a.d - d0) / 85.)); d < b.d;
           d += 85.)
        support(blend(a, b, (d - a.d) / (b.d - a.d)), false);
      return;
    }
    auto it = std::ranges::lower_bound(line.structures, i + 1, {},
                                       &city::Structure::last);
    assert(it != line.structures.end() && it->first <= i && it->spans > 0);
    auto start = nodes[it->first].distance;
    auto k = std::max(1, int(std::floor((a.d - start) / it->span)));
    for (; k < int(it->spans); ++k) {
      double d = start + k * it->span;
      if (d >= b.d)
        break;
      if (d >= a.d)
        support(blend(a, b, (d - a.d) / (b.d - a.d)), false);
    }
  }

  static constexpr unsigned facets = 16;
  static D vault(const Section &s, unsigned j, bool outer) {
    const auto theta = std::numbers::pi * j / facets;
    return s.at(-(s.w + (outer ? .8 : 0.)) * std::cos(theta),
                5.6 + (outer ? 3. : 2.4) * std::sin(theta));
  }

  void tunnel(const Section &a, const Section &b) {
    // Inner and outer shells occlude light independently of hillside LOD.
    for (unsigned j = 1; j <= facets; ++j) {
      face(vault(a, j, false), vault(a, j - 1, false), vault(b, j - 1, false),
           vault(b, j, false), liner, true, a.d);
      face(vault(a, j - 1, true), vault(a, j, true), vault(b, j, true),
           vault(b, j - 1, true), concrete, true, a.d);
    }
    for (double sign : {-1., 1.}) {
      for (bool outer : {false, true}) {
        auto wall = [&](const Section &s, double z) {
          return s.at(sign * (s.w + (outer ? .8 : 0.)), z);
        };
        auto lo = ((sign > 0.) != outer) ? 0. : 5.6;
        face(wall(a, lo), wall(a, 5.6 - lo), wall(b, 5.6 - lo), wall(b, lo),
             outer ? concrete : liner, true, a.d);
      }
      // Recessed services at the spring line. Paired continuous
      // light channels attach to the underside of the arch.
      auto strip = [&](double x1, double z1, double x2, double z2, Finish f) {
        auto corner = [&](const Section &s, double dx, double z) {
          return s.at(.55 * sign * s.w + dx, z);
        };
        face(corner(a, x1, z1), corner(a, x2, z2), corner(b, x2, z2),
             corner(b, x1, z1), f, false, a.d);
      };
      strip(-.24, 7.8, -.24, 7.08, metal);
      strip(.24, 7.08, .24, 7.8, metal);
      strip(.24, 7.08, .15, 7.08, metal);
      strip(.15, 7.08, -.15, 7.08, lamp);
      strip(-.15, 7.08, -.24, 7.08, metal);
    }
  }

  void headwall(const Section &s, double outward) {
    const D exit = outward * glm::cross(s.z, s.x);
    const auto e = s.w + 4.;
    constexpr double top = 10.5;
    auto front = [&](D a, D b, D c, D d, Finish f) {
      if (outward < 0.)
        face(a, b, c, d, f);
      else
        face(b, a, d, c, f);
    };
    auto above = [&](D p) { return p + s.z * (top - glm::dot(p - s.p, s.z)); };
    for (unsigned j = 1; j <= facets; ++j) {
      D a = vault(s, j - 1, false), b = vault(s, j, false);
      D l = vault(s, j - 1, true), r = vault(s, j, true);
      front(a, b, r, l, stone);
      front(l, r, above(r), above(l), concrete);
      auto offset = exit * 2.;
      front(r - offset, l - offset, above(l) - offset, above(r) - offset,
            footing);
    }
    // Offset the coping toward daylight. Extend the cheeks back into
    // the hillside so there is no visible paper-thin edge.
    box(s, {0., -outward, top + .14}, {2. * e + .4, 2.4, .28}, stone);
    for (double sign : {-1., 1.}) {
      auto u = s.w + .8;
      auto cheek = [&](double x, double z) { return s.at(sign * x, z); };
      auto wall = [&](double left, double right, double high, Finish f) {
        if (sign < 0.)
          std::swap(left, right);
        front(cheek(left, -1.2), cheek(right, -1.2), cheek(right, high),
              cheek(left, high), f);
      };
      wall(s.w, u, 5.6, stone);
      wall(u, e, top, concrete);
      D back = exit * 2.;
      auto lb = cheek(u, -1.2) - back, rb = cheek(e, -1.2) - back;
      if (sign > 0.)
        std::swap(lb, rb);
      front(lb, rb, above(rb), above(lb), footing);
      auto p = cheek(e, -1.2), q = cheek(e, top);
      if (sign < 0.)
        std::swap(p, q);
      front(p, p - exit * 2., q - exit * 2., q, stone);

      // Battered wing walls flare out, ending clear of both lanes.
      auto wing = [&](double inside, double z, double run) {
        return cheek(s.w + 1.4 + inside + run / 3., z) + exit * run;
      };
      D a = wing(0., -1.2, 0.), b = wing(0., -1.2, 9.);
      D c = wing(0., 1.4, 9.), d = wing(0., 7.6, 0.);
      D thick = .8 * sign * s.x;
      if (sign < 0.) {
        std::swap(a, b);
        std::swap(c, d);
      }
      front(a, b, c, d, concrete);
      front(b + thick, a + thick, d + thick, c + thick, footing);
      front(d, c, c + thick, d + thick, stone);
      if (sign > 0.)
        front(c, b, b + thick, c + thick, stone);
      else
        front(a, d, d + thick, a + thick, stone);
    }
  }

  HighwayGeometry build() {
    const auto nodes = line.nodes;
    out.origin = .5 * (nodes[line.first].position + nodes[line.last].position);
    auto &m = out.mesh;
    for (unsigned i = line.first; i < line.last; ++i) {
      auto a = section(nodes[i]), b = section(nodes[i + 1]);
      const auto kind = nodes[i + 1].incoming;
      assert(b.d > a.d);
      // Subdivide fill against the terrain. Elevations remain on the
      // ECEF chord; the cross-section is shared by paving and collision.
      unsigned pieces = kind == Crossing::Surface
                            ? unsigned(std::ceil((b.d - a.d) / 12.))
                            : 1;
      auto left = a;
      for (unsigned j = 1; j <= pieces; ++j) {
        auto right = j == pieces ? b : blend(a, b, double(j) / pieces);
        pavement(left, right);
        rails(left, right, kind);
        if (kind == Crossing::Surface)
          slope(left, right);
        left = right;
      }
      switch (kind) {
      case Crossing::Surface:
        break;
      case Crossing::Tunnel:
        tunnel(a, b);
        if (i == 0 || nodes[i].incoming != kind)
          headwall(a, -1.);
        if (i + 2 == nodes.size() || nodes[i + 2].incoming != kind)
          headwall(b, 1.);
        break;
      case Crossing::RiverBridge:
      case Crossing::ValleyBridge:
      case Crossing::Viaduct:
        bridge(a, b);
        spans(i, a, b);
        break;
      }
    }
    m.subsets.push_back({0, unsigned(m.indices.size()), 0});
    if (!lighting.empty()) {
      m.subsets.push_back(
          {unsigned(m.indices.size()), unsigned(lighting.size()), 1});
      m.indices.insert(m.indices.end(), lighting.begin(), lighting.end());
    }
    m.finalize();
    return std::move(out);
  }
};
} // namespace

HighwayGeometry buildHighway(const Definition &w, const HighwaySlice &line) {
  assert(line.first < line.last && line.last < line.nodes.size());
  return Builder{w, line, {}, {}}.build();
}

std::vector<Material> highwayMaterials() {
  Material light;
  light.emissive = {4.2f, 4.f, 3.6f};
  return {env::cityAtlas(), light};
}
} // namespace omg::planet
