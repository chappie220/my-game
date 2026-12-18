#include "engine/environment/fields.hpp"
#include "game/industrial/fabrication.hpp"
#include "game/industrial/global_models.hpp"
#include <iostream>
namespace omg::industrial {
namespace {
using M = Matrix;
using namespace shop;
M at(V p) { return glm::translate(M(1), p); }
M pose(transport::Frame f) { return at(f.origin) * M(f.axes); }
M rotate(double angle, V axis = Z) { return glm::rotate(M(1), angle, axis); }
M scale(V s) { return glm::scale(M(1), s); }
std::uint64_t count(const Model &m) {
  std::uint64_t n = 0;
  for (auto &piece : m)
    n += piece.mesh->indices.size() / 3;
  return n;
}
Model atmosphere() {
  Tooling b;
  b.box(ivory, {}, {2., 2., 2.});
  for (auto &v : b.layers.at(Surface::Matte).vertices)
    v.metalRough = {0, 26};
  return b.finish();
}
Model landscape(const transport::AirRoute &route, V origin) {
  // The render origin follows the aircraft. Sample the planetary height
  // field in great-circle chart coordinates before conversion to float.
  Tooling b;
  constexpr int size = 72;
  V up = route.up(origin.x, origin.y - transport::AirRoute::fieldY - 340.);
  V along = normalize(cross(route.pole, up));
  auto axes = glm::transpose(glm::dmat3(along, cross(up, along), up));
  auto extent = route.lod(origin.z) == 8 ? 90000. : 45000.;
  auto &m = b.layers[Surface::Matte];
  for (int j = 0; j <= size; j++)
    for (int i = 0; i <= size; i++) {
      Point p = Point(origin) + Point(i - 36, j - 36) * (extent / 36);
      auto normal = route.up(p.x, p.y - transport::AirRoute::fieldY - 340);
      auto s = planet::sample(route.world, normal);
      auto a = axes * (normal * (route.world.radius + s.height) -
                       up * route.world.radius);
      auto n = axes * s.normal;
      auto t = normalize(cross(Y, n));
      m.vertices.push_back({a, n, s.color, {0, 28}, p, {t, 1}});
      if (i && j) {
        auto k = unsigned(m.vertices.size() - 1), d = unsigned(size + 1);
        m.indices.insert(m.indices.end(),
                         {k - d - 1, k - d, k, k - d - 1, k, k - 1});
      }
    }
  return b.finish();
}
Model waves(V eye, transport::Id tick, transport::Frame ship) {
  using transport::Seaway;
  Tooling b;
  auto t = tick / 60.;
  b.patch(teal, 312, 224, Z, [&](double a, double v) {
    double r = 6.52 * exp(7.37 * v) - 6.364;
    auto p = eye + V(r * cos(2 * pi * a), r * sin(2 * pi * a), 0);
    p.z = Seaway::height(Point(p), t);
    return p - eye;
  });
  auto &water = b.layers.at(teal.kind);
  auto ferry = Seaway::ferry(tick);
  double sign = (tick / Seaway::leg) % 2 ? -1. : 1.;
  std::array<Point, 30> trail{};
  for (int k = 0; k < 30; k++) {
    auto then = Seaway::ferry(tick + 2 * Seaway::leg - 12 * k);
    trail[k] = Point(then.world({-17. * sign, 0, 0}));
  }
  for (auto &sample : water.vertices) {
    V p = eye + V(sample.position);
    auto local = ferry.local(p);
    double foam = 0;
    if (std::abs(local.y) < 48 && std::abs(local.x) < 110 &&
        tick % Seaway::leg > Seaway::dwell) {
      for (int k = 0; k < 30; k++) {
        double d = distance(Point(p), trail[k]),
               r = distance(trail[0], trail[k]);
        double factor = exp(-k * .084);
        foam =
            std::max(foam, factor * (exp(-pow((d - 4. - r * .303) / 1.24, 2)) +
                                     .67 * exp(-d * d / 17)));
      }
      double bow = sign * local.x, y = std::abs(local.y);
      double radius = 5.11 * (1 - .98 * pow(std::abs(bow) / 18.1, 4));
      if (bow >= 0. && bow < 19.)
        foam += 1.66 * exp(-pow((y - radius - .38) / 1.24, 2));
      if (bow < 15. && bow > -64.)
        foam += (.832 + .35 * sin(bow * .91)) *
                exp(-pow((y - 4.11 - (13. - bow) * .214) / 1.59, 2));
      if (std::abs(bow) < 15.)
        foam += .86 * exp(-pow((y - 5.12) / .914, 2));
    }
    double edgeDistance =
        std::abs(local.y) -
        5.11 * (1. - pow(std::min(1., std::abs(local.x) / 18.1), 4.));
    double reflected = exp(
        -.193 * std::max(0., std::max(edgeDistance, std::abs(local.x) - 18.)));
    sample.albedo = Color(foam, reflected, 0);
    sample.uv = Point(p);
    sample.metalRough = {t, 27};
  }
  auto waterModel = b.finish();
  for (auto &part : waterModel)
    part.material.emissive = Color(ship.origin.x, ship.origin.y + 2000.,
                                   atan2(ship.axes[0].y, ship.axes[0].x) + 4.);
  return waterModel;
}
Model terminalGround(bool overseas) {
  Tooling b;
  Finish lawn{{.12, .211, .073}, Surface::Matte};
  b.box(lawn, {-23, 217, -1.552}, {3976, 1408, 2.743});
  b.box(lawn, {0, -1063, -2.174}, {3760, 1360, 3.921});
  b.box({{.296, .304, .323}, Surface::Tile}, {0, -116, -.179},
        {202., 34, .319});
  for (int i = -18; i <= 18; i++) {
    double x = 100. * i;
    for (double side : {-1., 1.}) {
      double y = 340 + side * 42;
      V p{x, y, 0};
      b.box(iron, p + .527 * Z, {3.278, .188, 1.208}, .046);
      b.box(safety, p + .731 * Z, {3.12, .201, .469});
      for (int j = -1; j <= 1; j++)
        b.box(black, p + V(.828 * j, 0, .72), {.453, .215, .24});
    }
    for (int j = 0; j < 5; j++)
      b.box({{.118f + .018f * j, .201f + .021f * j, .061f + .015f * j},
             Surface::Matte},
            {x, 409. + j * 30., -.177}, {99.82, 29.81, .081});
  }
  if (overseas) {
    b.box({{.082, .082, .074}, Surface::Asphalt}, {660, -124., -.147},
          {1076., 45., .28});
    metreChart(b, Surface::Asphalt, FieldFinish::Runway);
    b.box(lawn, {1808., -854., -1.54}, {408., 342., 2.89});
    b.box({{.251, .24, .215}, Surface::Tile}, {1580, -854., -.163},
          {520., 19., .282});
  }
  // A local airport cut and fill is feathered into the distant hill belt.
  for (double s : {-1., 1.}) {
    b.patch(lawn, 176, 36, Z,
            [&](double u, double v) {
              double x = (u - .5) * 20820;
              double h =
                  (overseas ? 643 : 311) + 135 * sin(.0017 * x + 3 * v) +
                  105 * cos(.004 * x + .008 * v) + 64 * sin(.007 * x - 4 * v) +
                  97 * cos(13 * v + x * .003) + 21 * sin(.019 * x - 17 * v);
              return V{x, s * (1866 + v * 3820),
                       -7. + h * pow(sin(v * pi), 1.6)};
            },
            {320, 61});
  }
  metreChart(b, Surface::Matte, FieldFinish::Grass);
  return b.finish();
}
Model portPaving() {
  Tooling b;
  b.box({{.356, .325, .296}, Surface::Concrete}, {-768, -.2, -1.334},
        {3072., 3072., 2.378});
  b.box({{.089, .091, .095}, Surface::Asphalt}, {10, 1631.25, -.146},
        {32., 192.5, .238});
  for (int k = 0; k < 160; ++k)
    b.box(ivory, {10., 88. + 10 * k, .007}, {.154, 4.366, .016});
  b.box({{.123, .118, .101}, Surface::Asphalt}, {413., 72., -.066},
        {690., 14., .111});
  b.box({{.184, .253, .109}, Surface::Orchard}, {2043., 72., -3.027},
        {550., 450., 5.98});
  for (double s : {-1., 1.})
    for (int k = 0; k < 6; k++) {
      V p{1804. + 38 * k, 72. + s * (61 + 21 * sin(k * 1.7)), 0};
      b.box(ivory, p + 3.31 * Z, {24., 15., 6.62});
      for (double d : {-1., 1.}) {
        auto a = p + V(0, d * 8.5, 6.71), c = p + 9.44 * Z;
        b.panel(navy, (a + c) * .5, 26. * X, a - c);
        b.box(teal, p + V(0, 7.56 * d, 4.117), {18.5, .149, 1.89});
      }
    }
  for (int i = 0; i < 153; i++) {
    auto mid = [](double x) { return V{x, transport::Seaway::spur(x), 0}; };
    double x = 72 + 4. * i;
    for (double s : {-1., 1.})
      b.beam(steel, mid(x) + s * .718 * Y, mid(x + 4) + s * .718 * Y, .121,
             .162);
    for (int k = 0; k < 5; k++)
      b.box(iron, mid(x + .8 * k) - .097 * Z, {.21, 2.346, .136});
  }
  metreChart(b, Surface::Asphalt, FieldFinish::Runway);
  return b.finish();
}
} // namespace
void drawGlobal(omg::Frame &f, const Commute &game, Models &models,
                float aspect) {
  using namespace transport;
  auto &g = *models.global;
  auto &air = game.air;
  auto &s = game.state();
  auto &v = s.voyage;
  auto &flight = v.flight;
  auto m = air.pose(flight.tick, flight.returning());
  V origin{game.corridor.end(), platformY, 0};
  auto world = game.cityFrame();
  V eye = world.local(game.eye()) - origin,
    dir = transpose(world.axes) * game.facing();
  bool aboard = v.mode == Carrier::Aircraft;
  bool port = !aboard && eye.y < 500 && eye.x < air.length / 2;
  bool far = eye.x > air.length / 2;
  bool high = aboard && m.altitude > 1500.;
  double fov = v.cockpit ? 1.122 : 1.014;
  if (game.outside && aboard) {
    bool docked =
        m.phase == FlightPhase::Gate || m.phase == FlightPhase::Arrived;
    eye = m.body.world(docked ? V(37., 24.1, 2.721) : V(37., 32., -11.64));
    dir = normalize(
        m.body.world(docked ? V(2., -1.6, 1.958) : V(-.92, 0, -2.59)) - eye);
    fov = docked ? .67 : .682;
  }
  if (game.outside && v.mode == Carrier::Ferry) {
    auto boat = Seaway::ferry(s.tick);
    eye = boat.world({31., 32., 5.92});
    dir = normalize(boat.world({-1., 0, 4.02}) - eye);
    fov = .651;
  }
  if (g.sky.empty()) {
    g.sky = atmosphere();
    g.airport(air);
    g.aircraft();
    g.port();
    g.surface = portPaving();
    g.base[0] = terminalGround(false);
    g.base[1] = terminalGround(true);
    std::clog << "[Global meshes] jet="
              << count(g.jet) + count(g.visor) + count(g.door)
              << " fan=" << count(g.fan) + count(g.rotor)
              << " strobe=" << count(g.strobe) << " mains=" << count(g.gear)
              << " nosewheel=" << count(g.noseGear)
              << " cabin=" << count(g.cabin) << " seat=" << count(g.chair)
              << " cockpit=" << count(g.flightDeck)
              << " HBA=" << count(g.field[0]) << " ALP=" << count(g.field[1])
              << " bridge=" << count(g.bridge)
              << " apron=" << count(g.apron) + count(g.hangars)
              << " quay=" << count(g.quay) << " crane="
              << count(g.crane) + count(g.hoist) + count(g.trolley) +
                     4 * count(g.rope)
              << " container=" << count(g.box) << " ship=" << count(g.ship)
              << " ferry=" << count(g.ferry) << " pier=" << count(g.pier)
              << '\n';
  }
  f.setDepthPost(false);
  f.eyeWorld = {};
  f.lights.clear();
  f.volumes.clear();
  f.draws.clear();
  f.visible = f.culled = 0;
  auto proj = glm::perspectiveRH_ZO(
      float(fov), aspect, high ? .149f : (game.outside ? 1.12f : .112f),
      high ? 214000.f : 36900.f);
  proj[1][1] *= -1;
  f.viewProjection = proj * glm::lookAtRH(Color(0), Color(dir), Color(Z));
  env::Cell cell;
  cell.up = cell.normal = normalize(air.globe(eye));
  double localHour = air.hour(s.tick);
  auto star = env::sunlight({}, localHour, cell);
  auto east = normalize(cross(air.pole, cell.up));
  auto sun = Color(transpose(glm::dmat3(east, cross(cell.up, east), cell.up)) *
                   star.direction);
  float radius = port ? 136.f : aboard && !game.outside ? 26.f : 83.f;
  auto ortho =
      glm::orthoRH_ZO(-radius, radius, -radius, radius, .3f, 5.f * radius);
  ortho[1][1] *= -1;
  f.shadows = true;
  f.sky = {0, 0, 1, -1};
  f.light = {sun,
             ortho * glm::lookAtRH(sun * 2.4f * radius, Color(0), Color(Z)),
             {1, .941, .862},
             float(5.77 * glm::smoothstep(-.048f, .28f, sun.z))};
  f.exposure = port ? 1.24f : 1.15f;
  f.fog = {.559, .679, .814, high ? .000002f : .000183f};
  f.clear = {.219, .465, .811};
  auto draw = [&](const Model &model, M root, bool shadow = true,
                  Color baseTint = Color(1)) {
    auto tr = glm::mat4(at(-eye) * root);
    for (auto &[mesh, material] : model) {
      bool show = intersectsFrustum(mesh->bounds, f.viewProjection * tr);
      bool cast =
          shadow && !material.blended() &&
          intersectsFrustum(mesh->bounds, f.light.shadowViewProjection * tr);
      if (show)
        ++f.visible;
      else
        ++f.culled;
      if (show || cast) {
        auto mat = material;
        mat.baseColor *= baseTint;
        f.draws.push_back(
            {mesh, 0, unsigned(mesh->indices.size()), show, cast, tr, mat});
      }
    }
  };
  auto light = [&](V p, float power, float r) {
    auto a = Color(p - eye);
    f.lights.push_back({{a, r},
                        {1, .826, .624, power},
                        {1, 0, 0, -2},
                        {r, r, a.z - r, a.z + .073f}});
    f.volumes.emplace_back();
  };
  auto &rail = *models.transit->rail;
  auto bus = [&](M tr) {
    draw(models.bus, tr);
    draw(g.busSign, tr);
    for (double sign : {-1., 1.})
      for (double axle : axles)
        draw(models.wheel, tr * at({axle, sign * 1.035, tyreRadius}));
    if (!AirRoute::busOpen(s.tick))
      for (double side : {-1., 1.})
        for (int i = 0; i < 2; i++)
          draw(models.busDoor,
               tr * at({doorX + side * (.75 - i * .5) * halfDoor, -1.176, 0}));
  };
  auto field = pose(air.field(far));
  if (!high) {
    if (!far) {
      draw(g.surface, M(1));
      // rail.terminal is the rail-view ground and flat sea proxy.
      // Here portPaving and the wave mesh own the same footprint.
      draw(rail.harbor, M(1));
      draw(rail.conventional, M(1));
      bus(pose(air.bus(s.tick)));
      if (eye.y < 2400)
        for (auto &lot : game.harbor.lots) {
          V p{lot.center - Point(origin), 0};
          if (distance(p, eye) > 2490.)
            continue;
          if (distance(p, eye) < 216 * game.fidelity.budget().detail) {
            if (auto shell = models.transit->frontage(lot)) {
              draw(*shell->first, at(p) * shell->second);
              continue;
            }
          }
          const bool mill = lot.zone == Zone::Industrial;
          const bool tower = !mill && (lot.id % 3 == 0 || lot.height > 110);
          const int kind = mill ? 2 : int(lot.id % 2);
          double half = tower ? 24. : 17.;
          auto tone = float(geology::fraction(lot.id));
          auto tinting =
              Color(.31f + .64f * tone, .42f + .49f * tone, .59f - .24f * tone);
          // A window remains visible at pixel scale on approach.
          auto &block = tower ? rail.office : models.transit->block[kind];
          draw(block,
               at(p) *
                   scale({lot.half.x / half, lot.half.y / half,
                          lot.height / (tower ? 105. : (mill ? 13. : 42.))}),
               true, tinting);
        }
    }
    city::Planting greenery;
    auto tree = [&](V loc, double size) {
      auto transform =
          at(-eye) * field * at(loc) * rotate(pi / 2, X) * scale(V(size));
      greenery.trees.push_back({glm::mat4(transform), false});
    };
    if (!port) {
      for (int i = 0; i < 62; i++) {
        double x = (i - 31) * 44.;
        if (std::abs(x) > 132.)
          tree({x, -106. - 14. * sin(i * 5.635), 0}, 1.38 + .23 * cos(4 * i));
      }
      draw(g.base[far], field);
      draw(g.field[far], field);
      draw(g.hangars, field);
      draw(g.apron, field);
      bool docked = !flight.running &&
                    distance(m.body.origin, air.field(far).origin) < 35;
      // Retract along the finger, keeping the hinge at the terminal wall.
      double span = docked ? 1. : .52;
      draw(g.bridge,
           field * at({12, -32, 0}) * scale({1., span, 1.}) * at({0, 32, 0}));
      auto shelter =
          far ? at({-12., -108., 0}) : at({14.27, -133., 0}) * rotate(pi * .5);
      draw(g.airportStop, field * shelter);
      for (double side : {-1., 1.}) {
        for (int k = 0; k < 5; k++)
          if (k >= (side > 0 ? 2 : 1))
            tree({side * (11. + 7 * k), -95., 1.14}, 1.24 + .119 * k);
        for (int k = 0; k < 46; k++) {
          double x = (k - 22) * 44.;
          tree({x, -178. - 14. * sin(4. * k), 0}, 2.24 + .51 * cos(k));
          tree({x, -194. - 8. * cos(k), 0}, 2.7 + .6 * sin(7 * k));
        }
      }
      if (far) {
        bus(pose(air.alpineBus(s.tick)));
        draw(g.airportStop, field * at({1109., -139., 0}) * rotate(pi));
        for (auto p : air.skyline) {
          auto tr = field * at({p.x, p.y, 0});
          if (distance(V(tr[3]), eye) < 210 * game.fidelity.budget().detail) {
            transport::Plot lot{
                {p.x, p.y},
                {28, 30},
                p.z,
                Zone::Research,
                city::derive(game.harbor.id, 823,
                             unsigned(std::abs(p.x * 37 + p.y)))};
            if (auto shell = models.transit->frontage(lot)) {
              draw(*shell->first, tr * shell->second);
              continue;
            }
          }
          if (p.z > 120)
            draw(rail.office, tr * scale({1.01, 1.07, p.z / 105.}));
          else
            draw(models.transit->block[p.z < 60. ? 0 : 1],
                 tr * scale({1.494, 1.372, p.z / 42.}));
        }
      }
    }
    if (!greenery.trees.empty())
      greenery.draw(f);
  }
  if (!port && distance(m.body.origin, eye) < 2000) {
    auto tr = pose(m.body);
    bool cabin = aboard && !game.outside;
    draw(g.jet, tr);
    if (flight.running && flight.tick % 72 < 5)
      draw(g.strobe, tr, false);
    draw(cabin ? g.windshield : g.visor, tr, false);
    if (flight.running || distance(eye, m.body.origin) > 150)
      draw(g.door, tr);
    for (double side : {-1., 1.}) {
      auto motor = tr * at({2.29, side * 5.592, -1.697});
      draw(g.fan, motor);
      draw(g.rotor,
           motor * rotate(flight.running ? flight.tick * .287 : 0., X));
      if (m.gear > 0)
        draw(g.gear, tr * at({-2.104, 2.92 * side, -1.}) *
                         rotate(-side * 1.567 * (1. - m.gear), X) * at(Z));
    }
    if (m.gear > 0)
      draw(g.noseGear, tr * at({13.618, 0, -1.}) *
                           rotate(1.567 * (1. - m.gear), Y) * at(Z));
    if (cabin) {
      draw(g.cabin, tr);
      draw(g.flightDeck, tr);
      if (!v.cockpit) {
        for (int i = -12; i < 12; i++)
          for (double sign : {-1., 1.})
            for (int j = 0; j < 3; j++)
              draw(g.chair,
                   tr * at({.84 * (i + .5), sign * (.567 + .514 * j), 0}) *
                       scale({.921, .94, .981}));
        for (int i = -3; i <= 3; i++)
          light(m.body.world({3. * i, 0, 2.17}), 1.16, 3.37);
      } else {
        int code = int(m.altitude) * 10000 + int(m.speed * 2) * 16 +
                   int(flight.pilot.checks);
        if (code != g.screen) {
          g.displays = flightScreens(m, flight.pilot.checks);
          g.screen = code;
        }
        draw(g.displays, tr, false);
        light(m.body.world({15.07, .649, 1.958}), 5.27, 3.01);
        light(m.body.world({14.85, -.869, 1.46}), 1.8, 2.78);
      }
    }
  }
  auto oceanShip = v.ship.pose(air, s.tick);
  if (port || (far && !high)) {
    auto shipTravel = v.ship.distance(air);
    auto dock = far ? field * at({2011., -982., 0}) : at({768, 0, 0});
    draw(g.quay, dock);
    if (!far) {
      draw(g.pier, dock * at(72. * Y));
      draw(g.pier, at({1768, 72, 0}) * rotate(pi));
    }
    double loadingTime = double(v.ship.elapsed) / Shipping::handling;
    bool working = !far && v.ship.tons && loadingTime < 1;
    double loadX = std::lerp(-22., 27., glm::smoothstep(.27, .72, loadingTime));
    double lift = glm::smoothstep(0., .27, loadingTime);
    double loadZ = lift * 23.79 - glm::smoothstep(.72, 1., loadingTime) *
                                      (23.79 - oceanShip.origin.z - 22.624);
    for (double y : {-77.48, -171., -253.}) {
      draw(g.crane, dock * at(y * Y));
      bool hold = working && y == -77.48;
      auto trolley = dock * at({hold ? loadX : 31., y, 0});
      double height = hold ? loadZ + 2.597 : 27.1;
      draw(g.trolley, trolley);
      draw(g.hoist, trolley * at(height * Z));
      for (double x : {-1., 1.})
        for (double yy : {-5.78, 5.78})
          draw(g.rope, trolley * at({x, yy, height + .65}) *
                           scale({1., 1., 30.46 - height}));
    }
    auto container = [&](M tr, int j) {
      constexpr Color colors[]{{.61, .124, .041},
                               {.015, .249, .317},
                               {.838, .419, .039},
                               {.198, .416, .237},
                               {.541, .576, .579}};
      draw(g.box, tr, true, colors[unsigned(j) % 5]);
    };
    for (int x = 0; x < 4; ++x)
      for (int i = 0; i < 10; ++i)
        for (int k = 0; k < 2 + (i % 3); k++)
          container(dock * at({-86. + 7.81 * x, -85. - 13.8 * i, 2.602 * k}) *
                        rotate(pi * .5),
                    x + 3 * i + 7 * k);
    if (distance(oceanShip.origin, eye) < 3500.) {
      auto ship = pose(oceanShip);
      if (shipTravel == (far ? air.length : 0.))
        draw(g.lines, dock);
      draw(g.ship, ship);
      for (int j = -3; j <= 4; j++)
        for (int i = -3; i <= 3; i++)
          for (int k = 0; k < 3 + (j % 2 == 0); k++) {
            if (j == -3 && i == 0)
              continue;
            container(ship * at({12.63 * j, 2.62 * i, 12.216 + 2.602 * k}),
                      k + 3 * i + j + 26);
          }
      if (v.ship.tons) {
        // One physical load changes frame at the spreader. It is never
        // drawn on deck and on the quay at the same time.
        if (working)
          container(dock * at({loadX, -77.48, loadZ}) * rotate(pi / 2), 2);
        else
          container(ship * at({50.52, 0, 22.624}), 2);
      }
    }
    auto ferry = Seaway::ferry(s.tick);
    if (!far)
      draw(g.ferry, pose(ferry) * at(-2.4 * Z));
    g.water = waves({eye.x, eye.y, 0}, s.tick, oceanShip);
    draw(g.water, at({eye.x, eye.y, 0}), false);
  } else if (high) {
    if (g.terrain.empty() || distance(eye, g.anchor) > 4106 ||
        g.detail != air.lod(eye.z)) {
      g.anchor = eye;
      g.detail = air.lod(eye.z);
      g.terrain = landscape(air, eye);
    }
    for (auto &part : g.terrain)
      part.material.emissive = Color(eye + V(12000, 12000, 0));
    draw(g.terrain, at({g.anchor.x, g.anchor.y, 0}), false);
  } else {
    g.water = waves({eye.x, eye.y, 0}, s.tick, oceanShip);
    draw(g.water, at({eye.x, eye.y, 0}), false);
  }
  for (auto &part : g.sky)
    part.material.emissive = Color(eye + V(12000, 12000, 0));
  draw(g.sky, at(eye) * scale(V(high ? 104000. : 19040.)), false);
}
} // namespace omg::industrial
