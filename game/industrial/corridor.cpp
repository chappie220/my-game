#include "game/industrial/fabrication.hpp"
#include "game/industrial/rail_models.hpp"
#include <format>
namespace omg::industrial {
namespace {
using namespace shop;
using namespace transport;
using B = Tooling;
using M = Matrix;
constexpr Finish cement{{.571, .538, .491}, Surface::Concrete},
    track{{.348, .338, .295}, Surface::Stone},
    plaster{{.518, .483, .436}, Surface::Enamel},
    copper{{.586, .32, .143}, Surface::Brushed};
M at(V p) { return glm::translate(M(1), p); }
M pose(transport::Frame f) { return at(f.origin) * M(f.axes); }
M turn(double a) { return glm::rotate(M(1), a, Z); }
V terrain(const world::RailPage &cell, int k, double y) {
  const auto &slice = cell.slices[k];
  auto p = slice.paths[0].origin;
  double x = slice.station, d = std::abs(y);
  double roll = glm::smoothstep(196., 860., d);
  double ridge = 124 + 62 * sin(.005 * x + .003 * y) +
                 48 * cos(.009 * y - .002 * x) + 32 * sin(.016 * x + .021 * y) +
                 7 * sin(.047 * x + .06 * y) + 2.7 * cos(.061 * x - .052 * y) +
                 1.8 * sin(.109 * x - .027 * y) * cos(.085 * y + .033 * x);
  p.y += y;
  p.z = cell.terrain[k] + .79 * sin(.021 * y + .012 * x) + .51 * cos(.048 * y) +
        roll * ridge;
  // Meet both portal cuts on the same section. At the mouth the
  // exterior terrain meets the underside of the deck and the rock above
  // the lining ends behind the lintel. Outside the cut the rings agree.
  double inland = std::min(x - boreStart, boreEnd - x);
  double shoulder = std::abs(y + 16);
  double embankment = glm::smoothstep(-330., 0., inland) *
                      (1. - glm::smoothstep(56., 175., shoulder));
  double top = slice.paths[0].origin.z + 11.93;
  double cut =
      cell.bore ? 0. : 15. * (1. - glm::smoothstep(32., 48., shoulder));
  p.z = std::lerp(p.z, top - cut, embankment) +
        93. * glm::smoothstep(0., 735., inland) * exp(-.0021 * d);
  return p;
}
void countryside(B &b, const world::RailPage &cell, const Corridor &c,
                 V origin) {
  double u = cell.slices[0].station;
  if (u + c.start < Network::span - 64 || u > runLength - 2304)
    return;
  // Use the horizontal alignment as the valley axis. The height field
  // uses absolute chainage, including both end rings of each page.
  auto surface = [&](int k, double y) { return terrain(cell, k, y) - origin; };
  constexpr Finish grain[]{{{.286, .414, .094}},
                           {{.474, .593, .166}},
                           {{.149, .294, .074}},
                           {{.529, .456, .171}},
                           {{.192, .362, .159}}};
  for (int side : {-1, 1}) {
    for (int j = 0; j < 16; j++) {
      for (int k = 0; k < 75; k++) {
        double d = side * double(k) * 16.;
        auto p = surface(j, d), q = surface(j + 1, d),
             r = surface(j + 1, d + 16 * side), t = surface(j, d + 16 * side);
        auto id = city::derive(c.seed, 711,
                               unsigned(u / 128) * 211 + (side > 0 ? 99 : 0) +
                                   k / 3 + j / 8 * 331);
        auto f = k < 17 ? Finish{grain[id % 5].c, Surface::Paddy}
                        : Finish{{.044f, .148f, .068f}, Surface::Orchard};
        if (side < 0 && k == 8)
          f = {{.034, .206, .286}, Surface::Pool};
        quad(b, f, p, q, r, t, Z);
        auto &verts = b.layers.at(f.kind).vertices;
        for (auto it = verts.end() - 6; it != verts.end(); ++it) {
          auto &v = *it;
          double dx = v.position.x;
          int ring = int(std::lround(dx / 8));
          auto offset = cell.slices[ring].paths[0].origin;
          double dy =
              std::round((v.position.y + origin.y - offset.y) / 16.) * 16.;
          auto len = k < 17 ? 43. + double(id % 4) * 7. : 72.;
          v.uv = {(dx + u) / len, dy / len};
          if (k >= 17) {
            double h = v.position.z + origin.z;
            // Use the same slope-weighted, three-axis chart as M3 rock.
            constexpr double scale = 1. / (.39 * 42.);
            v.uv = glm::vec2((dx + u) * scale, dy * scale);
            v.metalRough = {20. + h * scale, 23};
            v.albedo *= float(.84 + .237 * sin(.015 * (u + dx) + dy * .021) +
                              .143 * cos(h * .049));
          }
          if (k < 17 && id % 3 == 1)
            std::swap(v.uv.x, v.uv.y);
          auto tangent = normalize(surface(std::min(ring + 1, 16), dy) -
                                   surface(std::max(ring - 1, 0), dy));
          auto n = normalize(
              cross(tangent, surface(ring, dy + 8) - surface(ring, dy - 8)));
          v.normal = n;
          v.tangent = glm::vec4(tangent, 1);
        }
        if (k < 16 && k % 3 == 0)
          b.beam({{.289, .309, .107}}, p + .025 * Z, q + .025 * Z, .804, .152);
      }
    }
  }
  if (cell.bore ||
      std::min(std::abs(u - boreStart), std::abs(u - boreEnd)) < 384)
    return;
  // Farm buildings with gabled roof planes and window reveals on the cut.
  if (int(u / 128) % 3 != 1)
    for (double offset : {-195., 155.})
      for (int i = 0; i < 7; ++i) {
        auto seed = city::derive(c.seed, 718, unsigned(u) + i);
        double h = 3.98 + 3. * geology::fraction(seed);
        V p = surface(2 + 2 * i, offset + (i % 2) * 22.);
        b.box(plaster, p + Z * (h * .5 - .8), {10., 8., h + 1.6});
        for (double side : {-1., 1.}) {
          auto e = p + Z * h + side * 4.5 * Y;
          b.panel(i % 2 ? iron : edge, (p + Z * (h + 2.7) + e) * .5, 11.42 * X,
                  e - p - Z * (h + 2.7));
          triangle(b, plaster, p + 5. * side * X + Z * h + Y * 4.,
                   p + 5. * side * X + Z * h - Y * 4.,
                   p + 5. * side * X + Z * (h + 2.7), X * side);
          for (double dx : {-3., -.9, 1.44, 3.45})
            b.box(navy, p + V(dx, side * 4.05, h - 1.2), {1.217, .131, 1.373});
        }
      }
}
void trees(city::Planting &grove, const world::RailPage &cell,
           const Corridor &c, V eye) {
  double u = cell.slices[0].station;
  if (cell.bore ||
      std::min(std::abs(u - boreStart), std::abs(u - boreEnd)) < 384 ||
      u + c.start < Network::span - 64 || u > runLength - 2304)
    return;
  for (int i = 0; i < 82; ++i) {
    auto seed = city::derive(c.seed, 721, unsigned(u) + i);
    auto sample = [&](int k) { return geology::fraction(seed + k); };
    double dist = i < 26   ? 9 + 20 * sample(0)
                  : i < 54 ? 54 + 28 * sample(0)
                           : 202 + 103 * sample(0);
    if (i % 2)
      dist = -(dist + 40.);
    auto p = glm::mix(terrain(cell, i % 16, dist),
                      terrain(cell, i % 16 + 1, dist), sample(4));
    if (distance(p, eye) > 495)
      continue;
    auto transform = at(p - eye - .56 * Z) * turn(2 * pi * sample(3)) *
                     glm::rotate(M(1), pi / 2, X);
    grove.trees.push_back(
        {glm::mat4(glm::scale(transform, V(1.28 + 1.85 * sample(2)))), false});
  }
}
void pier(B &b, V p) {
  b.patch(cement, 32, 20, X,
          [&](double u, double v) {
            double t = 2 * pi * u, r = 1 + .65 * pow(v, 11);
            return p + V{1.57 * r * cos(t), 2.387 * r * sin(t),
                         std::lerp(-68., -3.27, v)};
          },
          {9, 20});
  for (int i = 0; i < 11; ++i) {
    double d = 5.2 + i * 4.89;
    b.patch(track, 32, 1, X, [&](double a, double v) {
      double r = 1.022 + .65 * pow(1. - (d - 3.27) / 64.73, 11.);
      return p + V{1.57 * r * cos(2 * pi * a), 2.387 * r * sin(2 * pi * a),
                   -d - .077 * v};
    });
  }
  b.box(cement, p - 4.13 * Z, {4.24, 7.832, .47}, .104);
  b.box(cement, p - 3.58 * Z, {5.25, 10.87, 1.035}, .148);
  for (double side : {-1., 1.})
    b.box(iron, p + V(0, side * 3.183, -2.99), {1.66, 1.311, .235});
}
void mast(B &b, V p, double s) {
  for (double x : {-.153, .153})
    b.beam(steel, p + x * X - 1.5 * Z, p + x * X + 6.454 * Z, .074, .195);
  for (int k = 0; k < 16; k++)
    b.beam(steel, p + V(-.141, 0, -1.48 + .49 * k),
           p + V(.141, 0, -1.29 + .49 * k), .041, .129);
  b.box(cement, p - 1.437 * Z, {.674, .642, .538});
  V a = p - 4.22 * s * Y + 4.586 * Z;
  b.tube(inox, p + 3.815 * Z, a, .041, 8);
  b.tube(edge, p + 6.281 * Z, a, .031, 8);
  b.tube(steel, p + 5.971 * Z, p - 4.22 * s * Y + 5.647 * Z, .038, 8);
  for (int i = 0; i < 7; i++) {
    auto r = p + V(0, -s * (.363 + i * .093), 5.934);
    b.tube(iron, r, r - .048 * s * Y, .108, 10);
  }
}
void arch(B &b, V p, V q, bool portal, bool end = false) {
  for (double s : {-1., 1.}) {
    auto line = [&](V root, double t, double radius) {
      double angle = pi * .5 * t;
      return root + V(0, s * radius * cos(angle), 1.67 + radius * sin(angle));
    };
    if (!end) {
      b.beam(track, p + V(0, s * 8.01, .081), q + V(0, s * 8.01, .081), .257,
             3.431);
      b.patch(
          cement, 24, 1, -Z,
          [&](double u, double v) { return line(glm::mix(p, q, v), u, 8.); },
          {7, 4});
    }
    for (int i = 0; i < 16; i++) {
      b.beam(portal ? cement : edge, line(p, i / 16., 7.91),
             line(p, (i + 1) / 16., 7.91), portal ? .81 : .144,
             portal ? .83 : .168);
    }
    b.box(lamp, p + V(0, s * 7.649, 2.572), {3.7, .144, .079});
    if (portal) {
      // Split the rock face at the midpoint between the two bores.
      bool highSpeed = p.y > -12;
      double wing = (highSpeed && s < 0) || (!highSpeed && s > 0) ? 16.2 : 35.;
      b.box(cement, p + V(0, s * (wing + 8.) * .5, 4.327),
            {1.13, wing - 8., 16.087});
      b.box(cement, p + V(0, s * 4., 11.56), {1.07, 8., 3.753});
      for (int i = 0; i < 16; i++)
        quad(b, cement, line(p, i / 16., 8), line(p, (i + 1) / 16., 8),
             p + V(0, s * 8 * cos((i + 1) * pi / 32.), 10.),
             p + V(0, s * 8 * cos(i * pi / 32.), 10.), X);
    }
  }
}
} // namespace
Model RailModels::page(const world::RailPage &cell,
                       const transport::Corridor &c) {
  using namespace transport;
  B b;
  V origin = cell.slices.front().paths[0].origin;
  countryside(b, cell, c, origin);
  for (int j = 0; j < 16; j++) {
    auto &a = cell.slices[j];
    auto &z = cell.slices[j + 1];
    double u = a.station;
    if (u < -104 || u >= runLength + 72)
      continue;
    for (int group : {0, 1}) {
      V p = (a.paths[group * 2].origin + a.paths[group * 2 + 1].origin) * .5 -
            origin;
      V q = (z.paths[group * 2].origin + z.paths[group * 2 + 1].origin) * .5 -
            origin;
      double width = group ? 16.7 : 12.87;
      b.beam(cement, p - 2.32 * Z, q - 2.32 * Z, width - 1.26, 1.18);
      b.beam(plaster, p - 1.74 * Z, q - 1.74 * Z, width, .316);
      if (!cell.terminal && !cell.bore) {
        for (double side : {-1., 1.}) {
          V edgeOffset = side * Y * (width * .5 - .604);
          b.beam(steel, p + edgeOffset - 2.64 * Z, q + edgeOffset - 2.64 * Z,
                 .102, .102);
          b.beam(track, p + edgeOffset - 2.043 * Z, q + edgeOffset - 2.043 * Z,
                 .072, .146);
          if (j % 4 == 0)
            b.box(iron, p + edgeOffset - 2.371 * Z, {.145, .144, 1.063});
        }
      }
      b.beam(track, p - 1.523 * Z, q - 1.523 * Z, width - .611, .176);
      if (!cell.terminal && !cell.bore) {
        if (j % 4 == 0) {
          pier(b, p);
          if (cell.bridge) {
            auto toe = terrain(cell, j, group ? -35. : -2.6) - origin;
            b.box(track, toe - .43 * Z, {6.91, 8.37, 1.863}, .247);
            b.box(cement, toe + .414 * Z, {5.57, 6.711, .935}, .136);
            for (double s : {-1., 1.}) {
              b.box(steel, toe + V(2.157 * s, 0, .924), {.117, 5.335, .13});
              for (double off : {-1.89, 0., 1.89})
                b.tube(iron, toe + V(2.157 * s, off, .9),
                       toe + V(2.157 * s, off, 1.07), .109, 8);
            }
          }
        }
        for (double side : {-1., 1.}) {
          auto v = side * Y * (width * .5 - .14);
          b.beam(cement, p + v - 1.071 * Z, q + v - 1.071 * Z, .272, 1.011);
          b.beam(inox, p + v + .156 * Z, q + v + .156 * Z, .074, .065);
          b.panel(glass, (p + q) * .5 + v - .216 * Z, q - p, .707 * Z);
          for (int k = 0; k < 3; k++) {
            V o = glm::mix(p, q, k / 3.) + v;
            b.box(steel, o - .176 * Z, {.067, .081, .896});
          }
        }
      }
      if (cell.bore) {
        arch(b, p, q, u == boreStart);
        if (u == boreEnd - 8)
          arch(b, q, p, true, true);
      }
    }
    for (int lane = 0; lane < 4; lane++) {
      auto f = a.paths[lane], g = z.paths[lane];
      f.origin -= origin;
      g.origin -= origin;
      auto link = [&](Finish t, double y, double h, double width,
                      double height) {
        b.beam(t, f.world({0, y, h}), g.world({0, y, h}), width, height);
      };
      for (double s : {-1., 1.}) {
        link(steel, .718 * s, -1.268, .114, .217);
        link(inox, .718 * s, -1.167, .081, .036);
      }
      for (int k = 0; k < 12; k++)
        b.box(plaster, glm::mix(f.origin, g.origin, k / 12.) - 1.383 * Z,
              {.25, 2.568, .135}, 0, f.axes);
      if (lane < 2) {
        double dir = lane ? -1 : 1;
        link(copper, 0, 4.519, .027, .038);
        link(steel, 0, 5.643, .023, .024);
        b.tube(steel, f.origin + 4.538 * Z, f.origin + 5.641 * Z, .011, 6);
        if (!cell.terminal && !cell.bore && j % 5 == 0)
          mast(b, f.origin + 4.22 * Y * dir, dir);
        if (cell.terminal && j % 2 == 0)
          b.tube(edge, f.origin + 5.64 * Z, f.origin + 10. * Z, .039, 8);
        if (lane == 1) {
          for (double side : {-1., 1.}) {
            auto turnout = [&](unsigned index) {
              auto &gauge = cell.rails[4][index];
              return (side < 0 ? gauge.left : gauge.right) - origin - .03 * Z;
            };
            if ((u >= 120 && u < 760) ||
                (u >= runLength - 760 && u < runLength - 120))
              b.beam(inox, turnout(j), turnout(j + 1), .082, .061);
          }
        }
      }
    }
  }
  return b.finish();
}
void drawRail(omg::Frame &f, const Commute &g, const Models &models, V eye,
              const Submit &draw, const Illuminate &light) {
  using namespace transport;
  using enum Train;
  auto &rail = *models.transit->rail;
  auto &c = g.corridor;
  auto &s = g.state();
  auto &j = s.journey;
  auto &m = *models.transit;
  double u = eye.x - c.start;
  bool visit = u > runLength * .5;
  V location{visit ? c.end() : c.start, platformY, 0};
  auto station = at(location);
  std::erase_if(rail.corridor,
                [&](auto &k) { return !g.stream.pages.contains(k.first); });
  city::Planting grove;
  for (auto &[id, page] : g.stream.pages) {
    trees(grove, page, c, eye);
    auto &fr = page.slices[0].paths[0];
    if (!rail.corridor.contains(id))
      rail.corridor.emplace(id, rail.page(page, c));
    draw(rail.corridor.at(id), at(fr.origin));
    if (id % 4 == 0) {
      for (unsigned lane : {0u, 2u, 3u}) {
        auto k = lane == 0 ? G101 : lane == 2 ? K201 : F2;
        auto aspect = Corridor::signal(
            id * 128., j.motion(c, k, s.tick).station, s.controls.shutdown);
        draw(rail.signals[unsigned(aspect)],
             pose(page.slices[0].paths[lane]) * at({0, 2.656, 0}) *
                 turn(j.motion(c, k, s.tick).returning ? 0. : pi));
      }
    }
  }
  if (!grove.trees.empty())
    grove.draw(f);
  if (std::abs(eye.x - location.x) < 2200) {
    if (visit) {
      draw(rail.terminal, station);
      draw(rail.harbor, station);
      std::array<std::shared_ptr<std::vector<glm::mat4>>, 3> groups;
      for (auto &v : groups)
        v = std::make_shared<std::vector<glm::mat4>>();
      for (auto &lot : g.harbor.lots) {
        if (distance(Point(eye), lot.center) > 1500)
          continue;
        int k = lot.zone == Zone::Commerce  ? 0
                : lot.zone == Zone::Housing ? 1
                                            : 2;
        double half = k == 0 ? 24. : 17., height = k == 0   ? 105.
                                                   : k == 1 ? 42.
                                                            : 13.;
        groups[k]->emplace_back(glm::scale(
            at(V(lot.center, 0) - eye),
            V(lot.half.x / half, lot.half.y / half, lot.height / height)));
      }
      for (int k = 0; k < 3; k++)
        if (!groups[k]->empty())
          for (auto &[mesh, material] :
               (k == 0 ? rail.office : m.skyline[k == 1 ? 0 : 2])) {
            f.draws.push_back({mesh, 0, unsigned(mesh->indices.size()), true,
                               true, glm::mat4(1), material});
            f.draws.back().instances = groups[k];
            ++f.visible;
          }
      city::Planting plaza;
      for (double side : {-1., 1.})
        for (int i = 3; i <= 8; ++i) {
          auto tr = station * at({6.6 * i * side, 38.6, .639});
          plaza.trees.push_back(
              {glm::mat4(at(-eye) * tr * glm::rotate(M(1), pi / 2, X) *
                         glm::scale(M(1), V(1.63))),
               false});
        }
      plaza.draw(f);
      auto airport = at(location) * pose(g.air.bus(s.tick));
      draw(models.bus, airport);
      for (double sgn : {-1., 1.})
        for (double wheel : axles)
          draw(models.wheel, airport * at({wheel, sgn * 1.035, tyreRadius}));
      auto bus = pose(c.shuttle(s.tick));
      draw(rail.contact, bus);
      draw(models.bus, bus);
      draw(models.otherSigns[4], bus);
      unsigned phase = s.tick % 4860;
      double fold =
          phase >= 960
              ? 0
              : foldAngle * std::min({1., phase / 60., (960 - phase) / 60.});
      for (double side : {-1., 1.}) {
        for (double axle : axles)
          draw(models.wheel, bus * at({axle, 1.035 * side, tyreRadius}));
        for (int leaf = 0; leaf < 2; leaf++) {
          double span = halfDoor * .5,
                 dx = halfDoor - (leaf + .5) * span * cos(fold);
          draw(models.busDoor,
               bus *
                   at({doorX + side * dx, -1.176 + .5 * span * sin(fold), 0}) *
                   turn((leaf ? side : -side) * fold));
        }
      }
    }
    draw(rail.conventional, station);
    auto gate = station * at({1.66, 17, 0});
    draw(rail.gate, gate);
    auto q = g.terminalPoint();
    bool exiting = j.aboard == None && std::abs(q.x - 1.66) < 1.2 &&
                   q.y > 14.5 && q.y < 17.63;
    for (double sign : {-1., 1.})
      draw(rail.glassLeaf, gate * at({sign * .676, 0, 0}) *
                               turn((sign > 0 ? pi : 0.) +
                                    sign * (j.ticket || exiting ? 1.55 : 0.)));
  }
  for (auto k : {G101, K201, F2}) {
    auto trip = j.motion(c, k, s.tick);
    if (std::abs(trip.station - u) > 1180)
      continue;
    bool local = k == K201;
    if (k == F2) {
      auto rolling = [&](double x) {
        return pose(c.car(F2, trip, x)) * at({0, 0, -1.149});
      };
      draw(m.locomotive, rolling(0));
      for (int i = 0; i < 6; i++) {
        auto a = rolling(-16.5 - 13.65 * i);
        draw(m.emptyFlat, a);
        if (unsigned(i) < j.freight.load)
          draw(rail.flatSteel, a);
      }
      continue;
    }
    bool riding = j.aboard == k && !g.outside;
    int speed = int(std::round(std::abs(trip.velocity) * 3.6));
    for (int i : {-3, -1, 1, 3}) {
      double dx = i * 12.;
      bool front = std::abs(i) == 3;
      auto center = c.car(k, trip, dx);
      auto tr = pose(center);
      auto reverse = front && i < 0 ? turn(pi) : M(1);
      auto lead = tr * reverse;
      bool interior = distance(eye, center.origin) < 47;
      if (std::abs(trip.station - u) > 270 && !front) {
        draw(rail.farCar, tr);
        continue;
      }
      draw(front && !local ? rail.lead : rail.body, lead);
      if (front) {
        draw(local ? rail.localCap : rail.cap,
             lead * at({local ? 11.71 : 0., 0, 0}));
        if (!local) {
          draw(j.cab                                         ? rail.windshield
               : std::abs(center.origin.x - location.x) < 62 ? rail.canopyGlass
                                                             : rail.shield,
               lead);
          draw(rail.desk, lead);
          if (j.cab && i * (trip.returning ? -1 : 1) > 0) {
            auto aspect = c.cabSignal(trip, s.controls.shutdown);
            int limit = Corridor::limit(trip.station);
            int code = (limit * 4 + int(aspect)) * 400 + speed;
            if (!rail.displays.contains(code)) {
              if (rail.displays.size() >= 3)
                rail.displays.clear();
              rail.displays.emplace(code, deskScreens(speed, limit, aspect));
            }
            draw(rail.displays.at(code), lead);
          }
        }
      } else if (!local && i == -1)
        draw(rail.pantograph, tr);
      if (i != 3)
        draw(rail.vestibule, pose(c.car(k, trip, dx + 12)));
      for (double side : {-1., 1.})
        for (double end : {-8., 8.}) {
          if (front && !local && i * end > 0)
            continue;
          draw(rail.doors, tr * at({end + 1.187 * (side > 0 ? trip.door : 0.),
                                    side * 1.512, 0}));
        }
      if (!interior)
        continue;
      draw(front && !local ? rail.leadInside : rail.interior, lead);
      for (int a = -5; a <= 5; ++a) {
        if (front && !local && i * a >= 0)
          continue;
        for (double y : {-.537, -1.1, .537, 1.1})
          draw(rail.row, tr * at({a * 1.132, y, 0}));
      }
      if (!front) {
        int code = speed + 400 * int(trip.returning) + 800 * int(local);
        if (!rail.timetables.contains(code)) {
          if (rail.timetables.size() >= 4)
            rail.timetables.clear();
          auto label =
              std::format("{} {} KM/H    {}", local ? "K201" : "G101", speed,
                          trip.returning ? "INDUSTRIAL CITY" : "HARBOR CITY");
          Model panel;
          for (double side : {-1., 1.})
            panel.push_back(placard(std::u32string(label.begin(), label.end()),
                                    {side * 6.699, 0, 2.088}, -side * 1.651 * Y,
                                    .386));
          rail.timetables.emplace(code, std::move(panel));
        }
        draw(rail.timetables.at(code), tr);
      }
      if (riding && std::abs(j.local.x - dx) < 21.)
        for (double offset : {-8., -4., 0., 4., 8.})
          light(center.world({offset, 0, 2.203}), 5.411, 5.89, {1, .915, .787});
    }
  }
}
} // namespace omg::industrial
