#include "engine/architecture/power_site.hpp"
#include "game/industrial/fabrication.hpp"
#include "game/industrial/rail_models.hpp"
#include <format>
#include <iostream>
namespace omg::industrial {
namespace {
using namespace shop;
using Mat = glm::dmat4;
using enum transport::Service;
using B = Tooling;
Mat at(V p) { return glm::translate(Mat(1), p); }
Mat pivot(double angle) { return glm::rotate(Mat(1), angle, Z); }
Mat pose(transport::Frame f) { return at(f.origin) * Mat(f.axes); }
constexpr Finish street{{.116, .134, .137}, Surface::Asphalt},
    slab{{.469, .451, .429}, Surface::Tile},
    moss{{.129, .236, .113}, Surface::Stone};
void buildings(TransitModels &m) {
  B b;
  for (int k = 0; k < 3; k++) {
    bool mill = k == 2;
    double height = mill ? 13. : 42.;
    Finish paint = k == 0   ? Finish{{.78, .705, .579}, Surface::Enamel}
                   : k == 1 ? navy
                            : Finish{{.484, .55, .572}, Surface::Rib};
    // At district scale a window projects to a fraction of a pixel.
    // Retain the actual roof lines, with high-contrast land-use colours.
    constexpr Finish district[]{
        {{.88, .664, .369}}, {{.055, .408, .48}}, {{.459, .256, .167}}};
    b.box(district[k], {0, 0, height * .5}, {34, 32, height});
    b.box(k == 1   ? teal
          : k == 0 ? ivory
                   : steel,
          {0, 0, height + .63}, {34.13, 32.13, 1.323});
    m.atlas[k] = b.finish();
    for (int detail = 0; detail < 2; detail++) {
      b.box(paint, {0, 0, height * .5}, {34, 32, height}, detail ? .113 : 0.);
      b.box(edge, {0, 0, height + .297}, {34.4, 32.4, .614});
      b.box(steel, {-5.4, 3.2, height + 1.277}, {8, 6, 2.34});
      b.box(k == 2 ? teal : ivory, {0, 0, height - .512}, {34.25, 32.25, .982});
      for (int j = 0; j < (detail ? (mill ? 1 : 11) : (mill ? 1 : 3)); j++) {
        double z = mill ? 9. : detail ? 4.49 + j * 3.52 : 6.39 + 12.21 * j;
        b.box({{.07, .158, .196}, Surface::Tint}, {0, 0, z},
              {34.14, 32.14,
               detail ? 2.071
               : mill ? 2.1
                      : 9.85});
        if (detail) {
          for (double s : {-1., 1.}) {
            for (int i = -5; i <= 5; i++) {
              b.box(paint, {2.98 * i, 16.083 * s, z},
                    {k == 1 ? .116 : .453, .296, 2.334});
              b.box(paint, {17.073 * s, 2.78 * i, z}, {.256, .359, 2.336});
            }
            if (!k)
              b.box(ivory, {0, s * 16.51, z - .958}, {32.93, 1.094, .242});
          }
        }
      }
      if (detail) {
        for (double s : {-1., 1.}) {
          b.box(navy, {0, 16.14 * s, 1.636}, {12, .249, 3.272});
          b.box(steel, {0, 17.97 * s, 3.246}, {14.3, 4.3, .275});
          for (int n = -3; n <= 3; n++)
            b.box(inox, {n * 1.702, 16.301 * s, 1.589}, {.139, .202, 3.17});
        }
        for (int i = 0; i < 6; i++)
          b.box(steel, {9., -10. + i * 3.79, height + .652},
                {3.852, 2.779, 1.37});
      }
      (detail ? m.block[k] : m.skyline[k]) = b.finish();
    }
  }
}
void shelter(TransitModels &m) {
  B b;
  for (double x : {-3., 0., 3.}) {
    V a{x, 1.46, 0};
    b.tube(inox, a, a + Z * 2.73, .059, 18);
    b.tube(edge, a, a + .217 * Z, .124);
    b.beam(edge, a + 2.693 * Z, a - 2.331 * Y + 2.771 * Z, .079, .088);
    b.beam(inox, a + 2.119 * Z, a - 1.491 * Y + 2.751 * Z, .061, .073);
  }
  b.panel(glass, {0, .375, 2.748}, 6.841 * X, 2.5 * Y - .082 * Z);
  b.box(teal, {0, -.88, 2.724}, {6.873, .128, .414}, .052);
  b.box(lamp, {0, -.721, 2.644}, {6.436, .127, .061});
  for (double x : {-1.5, 1.5})
    b.panel(glass, {x, 1.456, 1.298}, 2.96 * X, 2.331 * Z);
  b.box(navy, {-2.05, 1.19, 1.29}, {1.333, .251, 2.315}, .068);
  b.panel(sheet(Surface::RailMap), {-2.05, 1.056, 1.475}, 1.213 * X, 1.572 * Z);
  for (int j = 0; j < 9; j++)
    b.box(inox, {.774, .681 + .063 * j, .499}, {3.29, .053, .069}, .017);
  for (double x : {-.68, .78, 2.194}) {
    b.tube(edge, {x, .959, 0}, {x, .959, .749}, .058);
    b.tube(inox, {x, .959, .746}, {x, .59, .746}, .026);
  }
  m.stop = b.finish();
  for (int i = 0; i < 2; i++)
    m.lineSigns[i].push_back(
        placard(i ? U"B3  RESEARCH   /   HSR" : U"B2  CENTRAL   /   WORKS",
                {0, -.951, 2.72}, 4.445 * X, .379));
  for (double s : {-1., 1.}) {
    V p{0, 13.11 * s, 0};
    b.tube(steel, p, p + Z * 7.731, .073, 14);
    b.tube(edge, p, p + .764 * Z, .134);
    b.beam(inox, p + 7.064 * Z, p + V(0, -2.684 * s, 8.208), .073, .091);
    b.box(navy, p + V(0, -2.621 * s, 8.214), {.396, 1.267, .161}, .073);
    b.box(lamp, p + V(0, -2.621 * s, 8.131), {.295, 1.112, .024});
  }
  m.streetLights = b.finish();
  b.box(moss, {0, 0, .137}, {3.05, 1.78, .32}, .079);
  for (double side : {-1., 1.}) {
    b.box(slab, {0, side * .893, .201}, {3.31, .175, .405}, .047);
    b.box(slab, {side * 1.561, 0, .201}, {.195, 1.677, .402}, .036);
    b.box(steel, {0, side * .969, .296}, {3.245, .054, .038});
    for (int i = -6; i <= 6; i++)
      b.box(wood, {i * .213, side * 1.071, .442}, {.192, .417, .079}, .019);
  }
  m.planter = b.finish();
}
void terrain(TransitModels &m, const transport::Network &n) {
  B b;
  auto rect = [&](Finish f, double x, double y, double w, double d, double z) {
    b.patch(f, 1, 1, Z,
            [=](double u, double v) { return V(x + u * w, y + d * v, z); },
            {w / 3, d / 3});
  };
  double span = n.span;
  rect(moss, -12000, -18000, 36000, 36000, -3.26);
  rect({{.226, .273, .214}, Surface::Stone}, 0, -span * .5, span, span, -1.84);
  for (int i = 0; i < 50; i++) {
    double x = i * n.pitch, y = x - span * .5;
    // Reserve the sunken HSR alignment and both entrance wells.
    for (auto [lo, hi] :
         {std::pair{-4800., -132.}, {-77., -13.}, {13., 14.9}, {28., 4800.}}) {
      auto lot = i % 4 ? Finish{{.331, .338, .294}, Surface::Tile}
                       : Finish{{.252, .297, .239}, Surface::Tile};
      rect(lot, x + 8, lo, n.pitch - 16, hi - lo, -.093);
      rect(street, x - 8, lo, 16, hi - lo, -.082);
      for (double d : {-4., 4.})
        rect(ivory, x + d, lo, .18, hi - lo, -.042);
    }
    if (y != 0)
      rect(street, 0, y - 8, span, 16, -.076);
  }
  double throat = n.metro.x[2] - 40;
  rect(slab, 0, -132, throat, 55, -.093);
  for (auto [lo, hi] : {std::pair{-132., -123.},
                        {-117., -112.3},
                        {-107.7, -87.14},
                        {-78.05, -77.}})
    rect(slab, throat, lo, span - throat, hi - lo, -.1);
  rect(street, 0, -11.65, span, 23.3, 0);
  for (int i = 0; i < 400; i++) {
    double x = i * 24.;
    V a{x, n.greenway(x), .011}, b2{x + 24, n.greenway(x + 24), .011};
    for (double side : {-1., 1.})
      b.panel(moss, (a + b2) * .5 + side * Y * 73., b2 - a, 46. * Y);
    b.panel({{.038, .198, .236}, Surface::Enamel}, (a + b2) * .5, b2 - a,
            101. * Y);
  }
  for (int i = 0; i < 50; i += 4) {
    double x = i * n.pitch;
    b.box(street, {x, n.greenway(x), .032}, {16., 269., .042});
  }
  rect(slab, 0, -61.34, span, 49.69, -.002);
  rect(slab, 0, -77, n.metro.x[2] - 109, 15.66, -.003);
  rect(slab, 0, 11.65, span, 3.35, -.002);
  double start = 0;
  for (double x : n.metro.x) {
    rect(slab, start, 15, x - 4.6 - start, 13, .001);
    start = x + 4.6;
  }
  rect(slab, start, 15, span - start, 13, .001);
  rect(slab, 0, 28, span, 71., .001);
  for (int i = 0; i < 520; i++) {
    double x = 6.5 * i;
    for (double y : {-8., -4., 4., 8.})
      rect(ivory, x, y, 3., .109, .008);
    for (double y : {-.22, .22})
      rect(gold, x, y, 6.46, .094, .007);
  }
  for (auto k : {B2, B3})
    for (auto &s : n.line(k).stops) {
      auto p = s.platform;
      for (int i = -5; i <= 5; i++) {
        double x = p.x + 10.44;
        rect(ivory, x - 1.324, p.y + (i * 1.963), 2.83, .574, .017);
      }
      double dir = p.y > 0 ? 1 : -1;
      auto y = p.y + dir * 2.08;
      b.box(slab, {p.x, y, .047}, {13.2, 1.043, .115}, .047);
      for (double x : {-6.15, 6.15}) {
        b.tube(steel, {p.x + x, y, .078}, {p.x + x, y, .955}, .057);
        b.tube(gold, {p.x + x, y, .647}, {p.x + x, y, .911}, .063);
      }
      b.box(gold, {p.x, y - dir * .441, .112}, {12.99, .117, .013});
      if (k == B2) {
        auto at = V{p.x + dir * 4.74, y, 0};
        b.box(navy, at + 1.292 * Z, {.19, .159, 2.57}, .047);
        b.box(teal, at + 2.241 * Z, {.16, .94, .744}, .051);
        b.panel(sheet(Surface::B2North), at + .091 * X + 2.258 * Z, .837 * Y,
                .332 * Z);
      }
    }
  // Dedicated lanes and raised crossing tables join the residential return arc.
  for (double x : {n.eastStreet, n.westStreet()})
    rect(street, x - 3.7, 11.65, 7.4, n.crossStreet - 9, .004);
  rect(street, 0, n.crossStreet - 4.2, n.westStreet() + 5., 9.2, .005);
  for (double x = 0; x < n.westStreet(); x += 6.5)
    rect(ivory, x, n.crossStreet - .119, 2.96, .119, .012);
  for (double x : {n.eastStreet, n.westStreet()})
    for (int j = 0; j < 56; j++)
      rect(ivory, x - 2.43, 20 + j * 6.5, .089, 2.832, .013);
  // Stainless pedestrian rails on the curb between zebra crossings.
  for (auto &stop : n.line(B2).stops) {
    auto p = stop.platform;
    double side = std::copysign(1., p.y);
    for (int i = 0; i < 5; ++i) {
      V a{p.x + 16.27 + i * 2.46, 11.99 * side, 0};
      b.tube(inox, a, a + Z * .961, .048, 12);
      b.tube(navy, a, a + Z * .119, .083, 12);
      if (i != 4) {
        for (double h : {.216, .827, .953})
          b.tube(steel, a + h * Z, a + X * 2.46 + h * Z, .032, 12);
        for (int k = 1; k < 13; k++) {
          V q = a + X * (k * 2.46 / 13.);
          b.tube(edge, q + Z * .216, q + Z * .827, .014, 8);
        }
      }
    }
  }
  m.land = b.finish();
}
} // namespace
TransitModels::TransitModels(const transport::Network &n) {
  district(n);
  railway(n);
  subway();
  auto count = [](const Model &m) {
    size_t v = 0;
    for (auto &a : m)
      v += a.mesh->indices.size() / 3;
    return v;
  };
  std::clog << "[Transit meshes] street="
            << count(land) + count(streetLights) + count(stop) + count(entrance)
            << " concourse=" << count(concourse) + count(gates) + count(stairs)
            << " platform=" << count(platform) + count(psd) + count(backdrop)
            << " car=" << count(car) << " cab=" << count(nose)
            << " leaf=" << count(trainDoor) << " gangway=" << count(gangway)
            << " bore=" << count(tunnel) << " loco=" << count(locomotive)
            << " hopper=" << count(hopper) << " ore=" << count(ore)
            << " flat=" << count(flat)
            << " siding=" << count(siding) + count(warehouse)
            << " HSR=" << count(hsr) << " plots=" << n.blocks.size()
            << std::endl;
}
void TransitModels::district(const transport::Network &n) {
  terrain(*this, n);
  shelter(*this);
  buildings(*this);
}
void drawDistrict(Frame &f, const Commute &g, const Models &models,
                  float aspect, bool overview) {
  auto &n = g.network;
  auto &m = *models.transit;
  auto &s = g.state();
  auto &mob = s.mobility;
  auto world = g.cityFrame();
  V eye = world.local(g.eye()), dir = transpose(world.axes) * g.facing();
  auto &travel = s.journey;
  bool bore =
      travel.train() && transport::Corridor::tunnel(eye.x - g.corridor.start);
  if (g.outside && travel.train() && !bore) {
    auto train = travel.motion(g.corridor, travel.aboard, s.tick);
    auto anchor = g.corridor.car(travel.aboard, train, 0.);
    double d = train.returning ? -1. : 1.;
    eye = anchor.world({62.3 * d, 20.7, 5.27});
    dir = normalize(anchor.world({34.25 * d, 0, -1.126}) - eye);
  }
  bool underground = !overview && (bore || g.depth() < -.1);
  if (overview) {
    eye = mapEye;
    dir = normalize(V(2512, 468, 0) - eye);
  }
  f.eyeWorld = {};
  f.setDepthPost(!overview && !travel.train() && eye.x < n.span);
  f.lights.clear();
  f.volumes.clear();
  f.draws.clear();
  f.visible = f.culled = 0;
  float fov = 1.058f;
  if (overview)
    fov = 1.019f;
  else if (g.outside)
    fov = .749f;
  else if (!travel.train()) {
    double harbor =
        glm::smoothstep(-55., -42., eye.y) *
        (1. - glm::smoothstep(50., 90., std::abs(eye.x - g.corridor.end())));
    double terminal =
        (1. - glm::smoothstep(-59., -43., eye.y)) *
        (1. - glm::smoothstep(73., 120., std::abs(eye.x - g.corridor.start)));
    fov -= float(.298 * harbor + .172 * terminal);
  }
  auto proj = glm::perspectiveRH_ZO(fov, aspect, overview ? 10.f : .045f,
                                    overview ? 14500.f : 2048.f);
  proj[1][1] *= -1;
  f.viewProjection =
      proj * glm::lookAtRH(glm::vec3{}, glm::vec3(dir), glm::vec3(0, 0, 1));
  auto sun = normalize(overview ? glm::vec3(-.34, .68, .56)
                                : glm::vec3(.654, .348, .624));
  if (!overview && eye.x < g.corridor.start + 150 && eye.y < -59)
    sun = normalize(glm::vec3(.69, .061, .861));
  if (travel.train() && !travel.cab && !g.outside)
    sun = normalize(glm::vec3(.24, .948, .312));
  if (eye.x > g.corridor.end() - 128)
    sun = normalize(glm::vec3(.501, -.629, .609));
  float extent = overview ? 5920.f : travel.train() && g.outside ? 161.f : 47.f;
  auto ortho =
      glm::orthoRH_ZO(-extent, extent, -extent, extent, .3f, extent * 4.f);
  ortho[1][1] *= -1;
  auto center = overview ? glm::vec3(V{3780, 0, 0} - eye) : glm::vec3{};
  f.light = {sun,
             ortho *
                 glm::lookAtRH(center + sun * extent * 1.8f, center, {0, 0, 1}),
             {1, .925, .797},
             underground ? 0.f : 4.21f};
  f.shadows = !underground;
  f.sky = {0, 0, underground ? 0.f : 1.f, -1};
  f.fog = underground
              ? glm::vec4(.021, .029, .036, .008)
              : glm::vec4(.611, .708, .844, overview ? .000047 : .000155);
  f.clear = underground ? glm::vec3(.009) : glm::vec3(.39, .569, .779);
  f.exposure = underground ? 1.19 : 1.1;
  auto draw = [&](const Model &model, Mat matrix = Mat(1),
                  std::shared_ptr<std::vector<glm::mat4>> group = {}) {
    glm::mat4 tr(at(-eye) * matrix);
    for (auto &[mesh, material] : model) {
      bool show =
          group || intersectsFrustum(mesh->bounds, f.viewProjection * tr);
      bool cast =
          f.shadows && material.model != Material::Model::Glass &&
          (group ||
           intersectsFrustum(mesh->bounds, f.light.shadowViewProjection * tr));
      if (show)
        ++f.visible;
      else
        ++f.culled;
      if (show || cast) {
        f.draws.push_back({mesh, 0, unsigned(mesh->indices.size()), show, cast,
                           tr, material});
        f.draws.back().instances = group;
      }
    }
  };
  auto lum = [&](V p, double amount, double reach, Color colour) {
    auto a = glm::vec3(p - eye);
    auto r = float(reach);
    f.lights.push_back({{a, r},
                        {colour, float(amount)},
                        {1, 0, 0, -2},
                        {r, r, a.z - r, a.z + .15f}});
    f.volumes.emplace_back();
  };
  if (!overview && m.rail && (!underground || bore)) {
    drawRail(
        f, g, models, eye, [&](const Model &a, Matrix root) { draw(a, root); },
        lum);
    if (eye.x > n.span || bore)
      return;
  }
  if (!underground) {
    auto legacy = at(V(n.gateway, 0)) * pivot(pi);
    if (overview || eye.x < 340) {
      if (overview) {
        auto inv = glm::inverse(at(world.origin) * Mat(world.axes));
        Model survey;
        for (size_t i = 1; i < models.cityMeshes.size(); ++i)
          survey.push_back({models.cityMeshes[i], {}});
        draw(survey, inv);
      }
      draw(models.road, legacy);
      draw(models.head, legacy * at(g.field.mine.drift.portal));
      draw(models.institute, legacy * at(g.field.lab.lobby));
      draw(models.campusYard, legacy);
      auto station = at(V(n.gateway - architecture::powerSite::origin, 0));
      draw(models.stationShell, station);
      draw(models.switchyard, station);
      draw(models.freight, station);
    }
    draw(m.land);

    std::array<std::shared_ptr<std::vector<glm::mat4>>, 6> groups;
    for (auto &a : groups)
      a = std::make_shared<std::vector<glm::mat4>>();
    for (auto &b : n.blocks) {
      double d = distance(b.center, Point(eye));
      if (!overview && d > g.fidelity.budget().range)
        continue;
      if (!overview && d < 175 * g.fidelity.budget().detail) {
        if (auto shell = m.frontage(b)) {
          draw(*shell->first, at(V(b.center, 0)) * shell->second);
          continue;
        }
      }
      int k = b.zone == transport::Zone::Industrial ||
                      b.zone == transport::Zone::Energy
                  ? 2
              : b.zone == transport::Zone::Housing ? 0
                                                   : 1;
      auto tr =
          glm::scale(at(V(b.center, 0)), V(b.half.x / 17, b.half.y / 16,
                                           b.height / (k == 2 ? 13. : 42.)));
      groups[k + (!overview && d < 335 ? 3 : 0)]->emplace_back(tr);
    }
    for (int i = 0; i < 6; i++)
      if (!groups[i]->empty())
        draw(overview ? m.atlas[i]
             : i < 3  ? m.skyline[i]
                      : m.block[i - 3],
             Mat(1), groups[i]);
    for (double x : n.metro.x) {
      if (overview || std::abs(x - eye.x) < 441) {
        draw(m.entrance, at({x, 0, 0}));
        draw(m.stairs, at({x, 0, 0}));
      }
    }
    if (!overview) {
      city::Planting grove;
      for (int i = 0; i < 213; i++) {
        double u = 11.32 + 15.2 * i;
        if (std::abs(u - eye.x) > 280)
          continue;
        for (double y : {18.54, 34.72, -51., -20.96}) {
          if (std::abs(n.metro.x[n.metro.nearest(u)] - u) < 9.7 && y > 0)
            continue;
          if ((u < 470 && y < -40.) || std::abs(u - n.westStreet()) < 4.)
            continue;
          if (std::abs(u - eye.x) < 74 && y != -51.)
            draw(m.planter, at({u, y, 0}));
          auto tr = at(V(u, y, 0) - eye) * glm::rotate(Mat(1), pi / 2, X);
          grove.trees.push_back(
              {glm::mat4(glm::scale(tr, V(.942 + .527 * geology::fraction(i)))),
               false});
        }
      }
      grove.draw(f);
    }
    for (int i = 0; i < 140; i++)
      if (std::abs(eye.x - (7. + 24 * i)) < 185)
        draw(m.streetLights, at({7. + 24 * i, 0, 0}));
    for (auto k : {B2, B3}) {
      auto &line = n.line(k);
      for (auto &node : line.stops) {
        double sgn = node.platform.y > 0 ? 1. : -1.;
        double shelterY =
            node.platform.y > 100 ? n.crossStreet + 8 : sgn * 13.26;
        double pole = node.platform.x + (k == B2 ? -9.5 : -6.);
        Mat platform = at({pole, shelterY, 0}) * pivot(sgn > 0 ? 0. : pi);
        draw(m.stop, platform);
        draw(m.lineSigns[k == B3], platform);
      }
      for (unsigned i = 0; i < line.fleet; i++) {
        auto t = g.trip(k, i);
        auto vehicle = n.vehicle(k, t);
        if (distance(vehicle.origin, eye) > 520)
          continue;
        auto a = pose(vehicle);
        draw(models.bus, a);
        draw(models.otherSigns[(k == B3 ? 2 : 0) + (t.leg >= 2)], a);
        for (double side : {-1., 1.}) {
          double fold = transport::foldAngle * t.door,
                 span = transport::halfDoor * .5;
          for (int leaf = 0; leaf < 2; leaf++) {
            double offset =
                transport::halfDoor - (leaf + .5) * span * cos(fold);
            draw(models.busDoor, a *
                                     at({transport::doorX + side * offset,
                                         -1.176 + .5 * span * sin(fold), 0}) *
                                     pivot((leaf ? side : -side) * fold));
          }
          for (double x : transport::axles)
            draw(models.wheel,
                 a * at({x, 1.035 * side, transport::tyreRadius}) *
                     glm::rotate(Mat(1),
                                 line.edges[t.leg].length * t.fraction /
                                     transport::tyreRadius,
                                 Y));
        }
        if (mob.ride.line == k && mob.ride.vehicle == i)
          for (double x : {-2.64, -.561, 1.53, 3.17})
            lum(vehicle.world({x, 0, 2.33}), 3.1, 2.34, {1, .97, .9});
      }
    }
    draw(m.hsr, at({n.metro.x[2], -80, 0}));
    draw(m.siding);
    draw(m.warehouse, at({n.warehouseX, 0, 0}));
    auto &rail = s.chain.rail;
    auto t = transport::service(n.line(Freight), rail.tick);
    double u =
        std::lerp(n.mineX, n.warehouseX, t.leg ? 1. - t.fraction : t.fraction);
    if (overview || std::abs(u - eye.x) < 582) {
      draw(m.locomotive, pose(transport::freightPose(u)));
      for (int k = 0; k < 4; k++) {
        auto mat = pose(transport::freightPose(u - 16.5 - 13.65 * k));
        draw(k == 3 ? m.flat : m.hopper, mat);
        if (k < 3 && rail.load)
          draw(m.ore, mat);
      }
    }
    return;
  }
  unsigned station = n.metro.nearest(eye.x);
  double x = n.metro.x[station];
  auto local = at({x, 0, 0});
  auto t = g.trip(Metro);
  auto &line = n.line(Metro);
  double along = n.vehicle(Metro, t).origin.x;
  bool stopped = std::abs(along - x) < .001;
  if (std::abs(eye.x - x) < 64) {
    draw(m.stairs, local);
    draw(m.concourse, local);
    for (int j = -1; j <= 1; j++)
      for (double sign : {-1., 1.})
        draw(m.gates, local * at({j * 1.58 + sign * .615, 35.19, -6}) *
                          pivot(sign * (mob.paid ? 1.545 : 0.)) *
                          at({-sign * .306, 0, 0}));
    draw(m.platform, local);
    draw(m.backdrop, local);
    draw(m.stationSigns[station], local);
    for (double offset : transport::doorways)
      for (double sign : {-1., 1.})
        draw(m.psd,
             local * at({offset + sign * (.43 + (stopped ? .874 * t.door : 0.)),
                         66.209, -12}));
    auto wait =
        transport::nextArrival(line, mob.elapsed(Metro, s.tick), station);
    if (station == 1)
      wait = std::min(
          wait, transport::nextArrival(line, mob.elapsed(Metro, s.tick), 3));
    for (double u : {-15., 0., 15.})
      draw(m.boards[(wait + 3599) / 3600], local * at({u, 62.931, -8.508}));
  }
  if (eye.y < 53) {
    for (double y : {19., 25., 30., 35., 41., 47., 52.}) {
      for (double side : {-1., 1.}) {
        double z = y < 27    ? -.5 * (y - 15) + 3.1
                   : y >= 45 ? -3.14 - .5 * (y - 45)
                             : -2.377;
        lum({x + 2.196 * side, y, z}, y < 27 ? 19 : 28, 7.78, {1, .906, .792});
      }
    }
    return;
  }
  for (double u = 3 * floor(eye.x / 3) - 81; u < eye.x + 81; u += 3)
    if (std::abs(u - x) > 27.)
      draw(m.tunnel, pose(n.metro.pose(u)));
  if (std::abs(eye.x - x) < 49) {
    for (int k = -3; k <= 3; k++)
      lum({x + 7 * k, 62.21, -8.578}, 36., 9.29, {.954, .971, 1.});
  }
  if (std::abs(eye.x - along) < 109) {
    if (std::abs(eye.x - x) < 49)
      lum({x + 18.9, 65.926, -9.014}, 16.1, 5.446, {.781, .923, 1.});
    else
      for (int i = -3; i <= 3; i++) {
        auto p = n.metro.pose(along + i * 4.);
        lum(p.world({0, (i % 2 ? .95 : -.95), 1.51}), 2.1, 3.35,
            {.81, .951, 1.});
      }
    for (int car : {-1, 1}) {
      auto fr = n.vehicle(Metro, t, car);
      auto mat = pose(fr);
      draw(m.car, mat);
      auto front = mat * pivot(car > 0 ? 0 : pi);
      draw(m.nose, front);
      draw(m.trainSigns[t.leg < 2 ? 1 : 0], front);
      for (double side : {-1., 1.})
        for (double door : {-4., 4.})
          for (double leaf : {-1., 1.})
            draw(m.trainDoor,
                 mat *
                     at({door + leaf * (.396 + (side < 0 ? .844 * t.door : 0.)),
                         1.331 * side, 0}));
      for (double dx : {-5.73, -1.92, 1.92, 5.73})
        lum(fr.world({dx, 0, 2.14}), 4.14, 4.51, {1., .928, .846});
    }
    draw(m.gangway, pose(n.metro.pose(along)));
  }
}
} // namespace omg::industrial
