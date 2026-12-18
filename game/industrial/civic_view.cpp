#include "game/industrial/civic_models.hpp"
#include <chrono>
#include <iostream>
namespace omg::industrial {
namespace {
using M = Matrix;
M at(V p) { return glm::translate(M(1), p); }
M spin(double a) { return glm::rotate(M(1), a, Z); }
M scale(V s) { return glm::scale(M(1), s); }
} // namespace
void drawCivic(Frame &f, const Commute &game, Models &models, float aspect) {
  using namespace transport;
  auto &c = *models.civic;
  auto &city = *models.transit;
  auto &s = game.state();
  auto &task = s.line.jobs.task;
  auto base = game.cityFrame();
  V offset = V(game.corridor.end(), platformY, 0) +
             V(employment::Waterfront::origin, 0);
  V eye = base.local(game.eye()) - offset,
    dir = transpose(base.axes) * game.facing();
  bool inside = abs(eye.x - 186) < 18 && eye.y > 14 && eye.y < 44;
  bool driving = employment::Waterfront::driving(task);
  double fov = inside ? 1.276 : .938;
  if (driving) {
    bool truck = task.owner == employment::Occupation::TruckDriver;
    auto ahead = truck ? -X : Y;
    eye += truck ? V(6, -5, 3.4) : V(0, -3.3, 2.2);
    dir = normalize(V(s.worksite.vehicle(task.owner), 1) + 3. * ahead - eye);
  } else if (game.craneView && eye.x < 140.) {
    eye = {1., -62., 16.1};
    dir = normalize(V(.367, 1., -.012));
    fov = .907;
  } else if (game.craneView) {
    eye = {295, -63, 18};
    dir = normalize(V(311, 28, 15) - eye);
    fov = .929;
  }
  auto budget = game.fidelity.budget();
  bool wet = game.wet();
  double hour = game.civicHour(), angle = (hour - 6) * pi / 12;
  auto sun = normalize(Color(-cos(angle), -.714, sin(angle)));
  bool night = sun.z < 0;
  f.setDepthPost(true);
  f.eyeWorld = {};
  f.draws.clear();
  f.lights.clear();
  f.volumes.clear();
  f.visible = f.culled = 0;
  float r = inside ? 28. : float(budget.shadow);
  auto proj = glm::perspectiveRH_ZO(float(fov), aspect, inside ? .075f : .174f,
                                    39000.f);
  proj[1][1] *= -1;
  f.viewProjection = proj * glm::lookAtRH(Color(0), Color(dir), Color(Z));
  auto ortho = glm::orthoRH_ZO(-r, r, -r, r, .3f, r * 5.f);
  ortho[1][1] *= -1;
  f.shadows = !night;
  // The M7 atmosphere cube supplies its own optical depth. The walking
  // pass still resolves coverage and nearby contact occlusion.
  f.sky = {0, 0, 1, -1.25};
  f.light = {sun,
             ortho * glm::lookAtRH(2.4f * r * sun, Color(0), Color(Z)),
             {1, .916, .819},
             float(8.94 * glm::smoothstep(-.048f, .28f, sun.z))};
  f.exposure = night ? 1.91f : inside ? 1.174f : 1.077f;
  f.fog = night ? glm::vec4(.047, .068, .114, .000422)
                : glm::vec4(.39, .523, .712, .000322);
  f.clear = Color(f.fog);
  unsigned actors = 0;
  auto draw = [&](const Model &model, M tr, bool shadow = true,
                  bool reflect = true) {
    auto emit = [&](M root, bool mirror) {
      auto t = glm::mat4(at(-eye) * root);
      bool visible = false;
      for (auto &[mesh, material] : model) {
        bool show = intersectsFrustum(mesh->bounds, f.viewProjection * t);
        bool cast =
            f.shadows && !mirror && shadow && !material.blended() &&
            intersectsFrustum(mesh->bounds, f.light.shadowViewProjection * t);
        if (show) {
          visible = true;
          ++f.visible;
        } else
          ++f.culled;
        if (show || cast) {
          auto mat = material;
          mat.ao *= night ? .96f : inside ? .743f : .436f;
          if (wet && &model == &c.street) {
            mat.baseColor *= .35f;
            mat.roughness *= .62f;
          }
          f.draws.push_back(
              {mesh, 0, unsigned(mesh->indices.size()), show, cast, t, mat});
        }
      }
      if (visible && !mirror)
        ++actors;
    };
    emit(tr, false);
    if (wet && reflect)
      emit(at(-.01 * Z) * scale({1, 1, -1}) * tr, true);
  };
  auto light = [&](V p, float power, float radius, Color color) {
    auto a = Color(p - eye);
    f.lights.push_back({{a, radius},
                        {color, power},
                        {1, 0, 0, -2},
                        {radius, radius, a.z - radius, a.z + .18f}});
    f.volumes.emplace_back();
  };
  for (auto &part : c.sky)
    part.material.emissive = Color(eye + V(12000, 12000, 0));
  draw(c.sky, at(eye) * scale(V(19700.)), false, false);
  draw(c.terrain, M(1), false, false);
  draw(c.kiosk, M(1));
  draw(c.parking, M(1), false, false);
  if (!inside)
    draw(c.quay, M(1));
  auto contact = [&](V foot, double w, double h) {
    draw(c.contact, at(foot) * scale({w, h, 1}), false, false);
  };
  draw(c.street, M(1), true, false);
  draw(wet ? c.wet : c.dry, M(1), false, false);
  // Preserve the hero silhouette inside the near radius on every preset.
  auto close = [&](double x, double reach = 0.) {
    auto delta = V(x, 16, 0) - eye;
    auto d = length(delta);
    return game.fidelity.select(
               std::max(0., d - reach), dot(dir, delta) / std::max(d, 1.),
               driving ? 10.8 : 2.82) <= world::Fidelity::Street;
  };
  auto building = [&](const Model &model, double x) {
    if (close(x, 53.))
      draw(model, at({x, 14, 0}));
    else
      draw(city.skyline[2], at({x, 31., 0}));
  };
  building(c.hospital, 0);
  building(c.school, 55);
  building(c.fire, 108);
  building(c.mill, 251);
  building(c.frame, 314);
  building(c.dock, 377);
  contact({6.4, 10.74, .041}, 3.43, 7.66);
  contact({110., 9.6, .043}, 4.44, 10.38);
  for (double x : {0., 55., 108., 251., 314., 377.})
    contact({x, 14., .042}, 42., 9.);
  // Two different curb uses: short hospital visits under the trees and
  // a protected parking strip opposite the works.
  unsigned serial = 0;
  for (double x : {-29., 16., 22.3, 38., 65., 70.5, 282.97, 286.03, 289.09,
                   298.27, 301.33, 307.45, 319.69, 322.75, 325.81}) {
    bool court = x > 250;
    double y = court ? -15.93 : 5.52;
    auto car = models.car;
    constexpr Color paint[] = {{.381, .397, .372},
                               {.082, .116, .213},
                               {.097, .089, .087},
                               {.294, .066, .039},
                               {.184, .231, .249}};
    for (auto &part : car)
      if (part.mesh->vertices.front().metalRough.y == 9)
        part.material.baseColor = paint[serial % 5];
    ++serial;
    if (!close(x))
      continue;
    contact({x, y, .071}, court ? 3.1 : 6.29, court ? 6.22 : 3.22);
    draw(car, at({x, y, court ? .045 : 0.}) *
                  spin(court ? (serial % 2 ? pi / 2 : -pi / 2) : pi));
  }
  auto visitor = [&](double x, double y, double z, double turn, unsigned id) {
    if (distance(Point(eye), Point(x, y)) > 136.)
      return;
    contact({x, y, z + .006}, .87, .74);
    draw(c.people[id], at({x, y, z}) * spin(turn));
  };
  draw(city.stop, at({5.96, -9.3, .034}) * spin(pi));
  draw(city.stop, at({55.5, -9.3, .034}) * spin(pi));
  visitor(6., -8.6, .033, .179, 1);
  visitor(54., -9.2, .033, -.198, 0);
  visitor(32.8, -13.1, .033, 1.007, 1);
  visitor(28., -13.4, .033, -.927, 0);
  visitor(-3.1, 10.47, .033, 1.017, 0);
  visitor(-4., 11., .033, -1.893, 1);
  visitor(1.63, 9.82, .033, -.132, 1);
  visitor(41., 10.17, .033, -.89, 0);
  visitor(57.8, 10.61, .033, .41, 1);
  visitor(116., 9.7, .033, 1.525, 0);
  visitor(306., 11., .033, -.24, 1);
  visitor(322., 10., .033, .53, 0);
  if (inside)
    draw(c.floorGloss, M(1), false, false);
  draw(c.van, at({6.4, 10.74, .036}));
  draw(c.appliance, at({110., 9.6, .038}));
  draw(c.parcel, at({-1., 10, .036}));
  draw(c.parcel, at({54., 10, .036}));
  if (close(186)) {
    draw(c.lab, M(1));
    if (inside || length(V(186, 14, 0) - eye) < 90.) {
      for (int i = 0; i < 4; i++) {
        double y = 22. + 5 * i;
        V p{178.65, y, 0};
        p.z = .045;
        draw(c.cell, at(p));
        contact({182., y - 1.8, .059}, 1.76, 1.46);
        bool engaged =
            task.owner == employment::Occupation::AutomationEngineer &&
            task.active() && !task.pauses;
        auto phase = engaged ? s.tick * .023 : 1.31 * i;
        auto arm =
            industry::forward({1.114 + .49 * sin(phase),
                               .272 + .157 * cos(phase), 1.21, .067, 1.04, 0});
        for (int j = 0; j < 6; j++)
          draw(models.link[j], at(p + .78 * Z) * arm.links[j]);
        draw(c.hmi, at({181.96, y - 1.8, .056}) * spin(pi * .19));
      }
      for (double x : {171., 174., 202.1})
        for (double y : {23.7, 36.1})
          draw(c.racks, at({x, y, 0}));
      draw(c.racks, at({195.4, 40.02, 0}) * spin(pi * .5));
      auto fork = s.worksite.vehicle(employment::Occupation::ForkliftOperator);
      draw(c.fork, at(V(fork, .052)) * spin(pi));
      contact(V(fork, .064), 3.44, 5.76);
      bool loading = task.owner == employment::Occupation::ForkliftOperator &&
                     task.active() && task.stage == employment::Stage::Clamped;
      bool stowed = task.owner == employment::Occupation::ForkliftOperator &&
                    (task.stage == employment::Stage::Running ||
                     task.stage == employment::Stage::AwaitingInspection ||
                     task.stage == employment::Stage::Rework);
      double bed = loading ? .172 : 0.;
      if (stowed)
        draw(c.pallet, at({195.25, 38.63, .226}));
      else
        draw(c.pallet,
             at({195.25, loading ? fork.y + 1.63 : 28.63, bed + .054}));
      for (int k = 0; k < 6; k++)
        draw(c.pallet, at({198. + (k % 2) * 1.3, 25. + 2. * (k / 2), .05}));
    }
  }
  if (inside) {
    for (double x : {178.4, 184., 190., 197.2})
      for (double y : {19., 25., 31., 37.})
        light({x, y, 6.29}, 36, 10.6, {.838, .938, 1});
  } else {
    for (int k = -2; k <= 2; k++)
      light({25 * (std::round((eye.x + 12) / 25.) + k) - 12, 5.14, 8.013},
            night ? 226 : 9, 18, {1, .756, .548});
    for (double x : {0., 55., 94., 102., 110., 118.})
      light({x, 11.35, 4.21}, night ? 156 : 18, 12, {1, .673, .351});
    if (night) {
      for (double x : {98., 114.})
        light({x, 12.84, 6.32}, 19, 5.29, {1, .597, .289});
      light({105.3, 17.88, 4.26}, 168, 15, {1, .67, .39});
    }
  }
  auto truck = s.worksite.vehicle(employment::Occupation::TruckDriver);
  contact({truck.x + 7.71, truck.y, .018}, 19.5, 4.27);
  if (close(truck.x)) {
    auto rig = at(V(truck, 0)) * spin(-pi / 2);
    draw(c.truck, rig);
    if (distance(Point(eye), truck) < 62.)
      draw(c.people[2], rig * at({.587, 1.245, 1.619}) * spin(pi));
  }
  // Quay shuttle, scheduled for 30 s dwells at the civic platforms.
  auto phase = (s.tick + 41) % 18000;
  double shuttleX =
      phase < 1800   ? 82.
      : phase < 9000 ? 82. + 375. * glm::smoothstep(1800., 9000., double(phase))
      : phase < 10800
          ? 457.
          : 457. - 375. * glm::smoothstep(10800., 18000., double(phase));
  M bus = at({shuttleX, 3.68, 0}) * spin(phase < 9000 ? 0. : pi);
  if (close(shuttleX)) {
    contact({shuttleX, 3.68, .02}, 11.6, 3.83);
    if (night && !inside) {
      light({shuttleX, 3.68, 2.369}, 24, 6., {.96, .974, 1.});
      light({shuttleX - 5., 2.49, 1.87}, 27, 8., {1, .825, .64});
    }
    draw(models.bus, bus);
    if (distance(Point(eye), Point(shuttleX, 3.68)) < 60.)
      draw(c.people[2], bus * at({2.96, .719, .397}) * spin(-pi / 2));
    draw(models.frontSign[0], bus);
    for (double sign : {-1., 1.}) {
      for (auto axle : axles)
        draw(models.wheel, bus * at({axle, sign * 1.035, tyreRadius}));
      for (int i = 0; i < 2; i++)
        draw(models.busDoor,
             bus * at({doorX + sign * (.75 - i * .5) * halfDoor, -1.176, 0}));
    }
  }
  city::Planting trees;
  for (double x : {-44., -20., -13., 18., 36., 72., 87., 128., 137., 151., 165.,
                   245., 281., 351., 415.}) {
    V p{x, 9.33, 0};
    draw(city.planter, at(p));
    auto tr = at(p - eye + .285 * Z) * glm::rotate(M(1), pi / 2, X) *
              scale(V(1.18 + .16 * cos(x)));
    trees.trees.push_back({glm::mat4(tr), false});
  }
  for (double x : {-36., -19., -2., 14., 31., 43., 61., 72., 144., 158., 186.,
                   263., 286., 324., 363.}) {
    V p{x, -10, .041};
    draw(city.planter, at(p));
    trees.trees.push_back(
        {glm::mat4(at(p - eye + .263 * Z) * glm::rotate(M(1), pi / 2, X) *
                   scale(V(1.36))),
         false});
  }
  // The southern cycleway separates the transit stops from a linear park.
  for (double u : {-14., 8., 22., 35., 48., 66., 79., 108., 117., 136.}) {
    V p{u, -25.8 + 1.37 * cos(u), .074};
    auto t = at(p - eye) * glm::rotate(M(1), pi / 2, X) *
             scale(V(1.07 + .32 * cos(2. * u)));
    trees.trees.push_back({glm::mat4(t), false});
  }
  trees.draw(f);
  auto begin = std::chrono::steady_clock::now();
  std::array<unsigned, 5> tiers{};
  auto lot = [&](transport::Plot parcel) {
    auto p = V(parcel.center, 0), delta = p - eye;
    auto d = length(delta);
    double cosine = dot(dir, delta) / std::max(d, 1.);
    auto tier = game.fidelity.select(d, cosine, driving ? 10.8 : 2.82);
    ++tiers[unsigned(tier)];
    if (d > budget.range || (cosine < -.1 && d > 100.))
      return;
    if (tier <= world::Fidelity::Street ||
        (d < 530. && parcel.zone != Zone::Industrial && budget.detail > .9)) {
      if (auto g = city.frontage(parcel)) {
        draw(*g->first, at(p) * g->second);
        return;
      }
    }
    int k = parcel.zone == Zone::Industrial ? 2
            : parcel.zone == Zone::Housing  ? 0
                                            : 1;
    draw(d < 713 * budget.detail ? city.block[k] : city.skyline[k],
         at(p) * scale({parcel.half.x / 17, parcel.half.y / 16,
                        parcel.height / (k == 2 ? 13. : 42.)}),
         d < budget.shadow, false);
  };
  for (auto l : game.harbor.lots) {
    l.center -= Point(offset);
    lot(l);
  }
  for (int i = 0; i < 8; i++)
    for (int j = 0; j < 5; j++) {
      auto key = city::derive(game.harbor.id, 841, 5 * i + j);
      lot({{-72. + 72 * i, 126. + 60 * j},
           {24, 20},
           i >= 5 ? 12. + double(key % 9) : 29. + double(key % 39),
           i >= 5 ? Zone::Industrial : Zone::Commerce,
           key});
    }
  double elapsed = std::chrono::duration<double, std::milli>(
                       std::chrono::steady_clock::now() - begin)
                       .count();
  if (game.headless)
    std::clog << "[Civic view] quality=" << unsigned(game.fidelity.quality)
              << " active_entities=" << actors << " tiers=" << tiers[0] << ','
              << tiers[1] << ',' << tiers[2] << ',' << tiers[3] << ','
              << tiers[4] << " stream_ms=" << elapsed << " facade_bytes="
              << (budget.uploadMiB << 20) - city.remainingBytes << '\n';
}
} // namespace omg::industrial
