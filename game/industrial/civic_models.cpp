#include "game/industrial/civic_models.hpp"
#include "game/industrial/fabrication.hpp"
#include "game/industrial/global_models.hpp"
#include "game/xiangzhou/presentation.hpp"
#include <iostream>
namespace omg::industrial {
namespace {
using namespace shop;
constexpr Finish porcelain{{.728, .776, .787}, Surface::Enamel},
    flooring{{.479, .535, .573}, Surface::Epoxy},
    green{{.031, .29, .227}, Surface::Epoxy};
void cleanHall(CivicModels &m) {
  Tooling b;
  // The filtration bay has no internal structure over the aisle. A higher
  // annex carries the rack line behind the transfer point.
  b.box(flooring, {186, 29, -.041}, {36, 30, .168});
  for (double x : {168., 204.})
    b.box(porcelain, {x, 29, 4.38}, {.32, 30, 8.76});
  b.box(porcelain, {186, 44, 4.38}, {36, .33, 8.76});
  b.box(porcelain, {186, 14, 6.48}, {36, .32, 4.2});
  for (double x : {175., 197.}) {
    b.box(porcelain, {x, 14, .49}, {14, .3, .98});
    b.panel(glass, {x, 14, 2.68}, 14. * X, 3.4 * Z);
    for (int i = -4; i <= 4; i++)
      b.box(silver, {x + 1.75 * i, 14, 2.69}, {.098, .224, 3.47}, .013);
  }
  for (double x : {182.1, 189.9}) {
    b.box(navy, {x, 14, 2.23}, {.24, .71, 4.46}, .052);
    for (int j = 0; j < 4; j++)
      b.box(safety, {x, 13.63, .44 + .31 * j}, {.246, .038, .175});
  }
  b.box(teal, {186, 13.79, 5.33}, {16, .159, 1.25}, .049);
  b.box(inox, {186, 12.32, 4.29}, {11, 3.85, .23}, .09);
  for (int i = 0; i < 3; i++) {
    double x = 183.92 + 7.09 * i;
    b.box(green, {x, 29, .050}, {2.45, 29, .009});
    for (double s : {-1., 1.})
      b.box(safety, {x + s * 1.31, 29, .052}, {.117, 29, .009});
    for (int k = 0; k < 5; k++)
      for (double s : {-1., 1.})
        b.beam(ivory, {x, 18. + k * 5, .063},
               {x + s * .38, 17.49 + k * 5, .063}, .1, .007);
  }
  for (int j = 0; j < 8; j++) {
    b.box(steel, {186, 15.55 + 3.91 * j, 8.04}, {36, .167, .392});
    for (int k = 0; k < 13; k++) {
      auto p = V(169.65 + k * 2.724, 15.82 + j * 3.729, 7.804);
      b.box(porcelain, p, {2.68, 3.67, .176});
      b.box(edge, p - .092 * Z, {1.56, 2.71, .103});
      b.box(j % 2 == 0 || k % 3 == 1 ? lamp : flooring, p - .15 * Z,
            {1.404, 2.56, .023});
      if (k % 3 != 1 && j % 2)
        for (int a = 0; a < 30; a++)
          b.box(steel, p + V(0, -1.21 + .083 * a, -.17), {1.32, .02, .026});
    }
  }
  b.box(navy, {186, 29, 8.52}, {36.6, 30.6, .29});
  for (int i = 0; i < 4; i++) {
    auto p = V(178.65, 22 + 5. * i, 0);
    b.box(green, p + V(0, 0, .014), {5.44, 4.66, .012});
    for (double s : {-1., 1.}) {
      V q = p + V(2.702, s * 2.259, 0);
      b.box(inox, q + 1.77 * Z, {.096, .096, 3.54}, .02);
      b.box(inox, q - 2.72 * X + 3.497 * Z, {5.44, .116, .098}, .02);
      b.panel(glass, q - 2.73 * X + 1.88 * Z, 5.34 * X, 3.17 * Z);
      b.tube(inox, q + V(-4., 0, 3.33), q + V(-4., 0, 7.59), .058, 16);
    }
    for (double h : {.22, 1.08, 3.5})
      b.box(inox, p + V(2.71, 0, h), {.1, 4.58, .117}, .019);
    b.panel(glass, p + V(2.72, 0, 1.86), 4.44 * Y, 3.24 * Z);
    b.box(navy, p + V(2.75, 0, 3.12), {.145, 2.32, .453}, .04);
  }
  for (auto &v : b.layers.at(Surface::Glass).vertices)
    v.metalRough.x = -32;
  for (double y : {23.7, 28.7, 33.7, 38.7}) {
    b.box(porcelain, {190, y, 3.9}, {.32, .33, 7.8}, .04);
    for (int j = 0; j < 3; j++)
      b.box(amber, {190, y - .171, .37 + .257 * j}, {.319, .027, .091});
  }
  // Pressure interlock and filter return grilles on the back wall.
  for (int i = 0; i < 28; i++)
    b.box(inox, {169.125 + 1.25 * i, 43.79, 4.08}, {.05, .069, 8.1});
  for (double s : {-1., 1.}) {
    double x = 184. + s * .823;
    b.box(navy, {x, 43.61, 1.72}, {1.646, .34, 3.44}, .059);
    b.box(porcelain, {x, 43.391, 1.64}, {1.579, .133, 3.24}, .031);
    b.box(tint, {x, 43.304, 1.92}, {1.146, .084, 1.25}, .04);
    b.box(inox, {x, 43.236, 1.2}, {1.38, .093, .074}, .027);
    b.box(teal, {x, 43.228, .48}, {1.49, .028, .636});
  }
  b.box(navy, {184, 43.437, 3.93}, {4.75, .45, .78}, .067);
  for (int i = 0; i < 4; i++) {
    auto p = V(189.2, 23.68 + i * 5, 0);
    b.box(porcelain, p + .637 * Z, {1.48, 2.5, 1.22}, .063);
    b.box(inox, p + 1.271 * Z, {1.588, 2.61, .134}, .031);
    for (int j = 0; j < 5; j++)
      b.box(steel, p + V(-.75, 0, .852 - .144 * j), {.03, 2.34, .062});
    motor(b, p + 1.35 * Z, .32, .63);
    dial(b, p + V(.33, -.776, 1.796), .167, .727);
    b.tube(inox, p + V(.122, .3, 1.35), p + V(.122, .3, 7.68), .137, 28);
    for (int j = 0; j < 3; j++)
      flange(b, p + V(.122, .3, 2.4 + j * 2.1), Z, .181, 8);
    b.box(safety, p + V(-.32, -1.16, .096), {1.66, .16, .14}, .035);
  }
  m.lab = b.finish();
  m.lab.push_back(
      placard(U"EXIT   /   AIRLOCK", {184, 43.203, 3.93}, 4.1 * X, .411));
  m.lab.push_back(placard(U"Q3   /   AUTOMATION LAB", {186, 13.694, 5.32},
                          10.85 * X, .744));
  for (int i = 0; i < 4; i++) {
    std::u32string text = U"CAL   /   0";
    text += char32_t('1' + i);
    m.lab.push_back(placard(text, {181.48, 22. + 5 * i, 3.12}, 1.85 * Y, .274));
  }
  b.box(inox, {0, 0, .36}, {1.41, 1.41, .72}, .074);
  flange(b, {0, 0, .729}, Z, .636, 18);
  for (double side : {-1., 1.}) {
    auto p = V(side * 1.212, -1.69, .54);
    b.box(porcelain, p, {1.257, 1.031, 1.05}, .065);
    b.box(inox, p + .579 * Z, {1.346, 1.09, .11}, .026);
    for (int i = 0; i < 8; i++)
      b.box(edge, p + V(-.53 + .15 * i, 0, .64), {.019, .934, .013});
    for (double x : {-.431, .431})
      flange(b, p + V(x, 0, .692), Z, .135, 6);
    b.box(teal, p + V(0, -.532, 0), {.843, .045, .597}, .019);
    b.box(steel, p + V(0, -.572, .169), {.41, .061, .04}, .017);
    hose(b, black, p + .12 * Z, {side * .78, -1., .44}, {.2 * side, -.69, .47},
         .054);
  }
  m.cell = b.finish();
  m.hmi = controls(1, {}, Surface::Active);
  m.fork = equipment(industry::Machine::Forklift);
  m.racks = equipment(industry::Machine::Rack);
  for (double x : {-.43, 0., .43})
    b.box(wood, {x, 0, .09}, {.135, 1.13, .18});
  for (int i = 0; i < 8; i++)
    b.box(wood, {0, -.53 + .15 * i, .194}, {1.17, .126, .028});
  for (double x : {-.275, .275})
    for (double y : {-.269, .269}) {
      auto p = V(x, y, .498);
      b.box({{.543, .329, .135}, Surface::Fabric}, p, {.537, .521, .58}, .017);
      b.box({{.67, .445, .219}}, p + .292 * Z, {.106, .516, .006});
      b.box(ivory, p - .262 * Y, {.183, .006, .088});
    }
  m.pallet = b.finish();
}
std::size_t triangles(const Model &m) {
  std::size_t n = 0;
  for (auto &p : m)
    n += p.mesh->indices.size() / 3;
  return n;
}
} // namespace
void CivicModels::publicWay() {
  using namespace shop;
  Tooling b;
  b.box(ivory, {}, {2, 2, 2});
  for (auto &v : b.layers.at(Surface::Matte).vertices)
    v.metalRough = {0, 26};
  sky = b.finish();
  Finish curb{{.432, .438, .41}, Surface::Stone},
      walk{{.426, .408, .379}, Surface::Tile};
  for (double s : {-1., 1.}) {
    b.box(walk, {161, s * 13.48, -.063}, {614, 12.74, .19});
    for (int i = 0; i < 208; i++)
      b.box(curb, {-130. + 3 * i, s * 7.116, -.044}, {2.993, .291, .284}, .021);
    b.box({{.228, .265, .201}, Surface::Concrete}, {-767, s * 506.7, -.324},
          {2470, 994, .4});
    b.box(ivory, {183, s * 6.68, .004}, {634, .116, .008});
    b.box(gold, {183, s * .125, .004}, {634, .11, .008});
    for (int j = 0; j < 80; j++)
      b.box(ivory, {-132. + j * 8, s * 3.34, .005}, {3.4, .122, .01});
    for (double x : {-31., 29., 76., 142., 226., 283., 348.})
      for (int i = 0; i < 7; i++)
        b.box(ivory, {x, s * (.67 + .926 * i), .006}, {3.76, .49, .012});
  }
  for (int i = 0; i < 23; i++) {
    V p{-112. + i * 25, 7.53, .041};
    b.tube(navy, p, p + .63 * Z, .181, 28);
    flange(b, p + .041 * Z, Z, .203, 8);
    b.tube(edge, p, p + 7.5 * Z, .085, 24);
    b.bend(edge, p + 7.49 * Z, p + 8.14 * Z, p + V(0, -.722, 8.21), .078);
    b.tube(edge, p + V(0, -.722, 8.21), p + V(0, -2.21, 8.21), .077);
    for (int k = 0; k < 3; k++)
      b.tube(inox, p + (.714 + .11 * k) * Z, p + (.755 + .11 * k) * Z, .103,
             20);
    p += V(0, -2.386, 8.207);
    b.box(navy, p, {.526, 1.346, .144}, .065);
    b.box(lamp, p - .077 * Z, {.434, 1.112, .043});
  }
  metreChart(b, Surface::Concrete, FieldFinish::Apron);
  street = b.finish();
  b.panel({{.108, .108, .108}, Surface::Asphalt}, {170, 0, -.005}, 650. * X,
          14.29 * Y);
  metreChart(b, Surface::Asphalt, FieldFinish::Runway);
  dry = b.finish();
  b.panel(glass, {170, 0, -.005}, 650. * X, 14.29 * Y);
  for (auto &v : b.layers.at(Surface::Glass).vertices) {
    v.metalRough.x = -30;
    v.uv = Point(v.position);
  }
  wet = b.finish();
  b.patch(glass, 1, 1, Z,
          [](double u, double v) { return V(u - .5, v - .5, 0.); });
  for (auto &v : b.layers.at(Surface::Glass).vertices)
    v.metalRough.x = -31;
  contact = b.finish();
  // Roadside scuppers and two strips of permeable granite.
  for (int i = 0; i < 59; i++)
    for (double s : {-1., 1.}) {
      V p{-112. + i * 10., s * 6.912, .019};
      b.box(navy, p, {1.22, .19, .023});
      for (int j = 0; j < 16; j++)
        b.box(steel, p + V(-.54 + .072 * j, 0, .013), {.033, .19, .013});
    }
  for (double x :
       {-23., -17., 9., 15., 38., 67., 79., 122., 138., 163., 236., 262.}) {
    V p{x, 7.98, .03};
    b.tube(inox, p, p + .927 * Z, .087, 20);
    b.tube(navy, p + .61 * Z, p + .764 * Z, .089, 20);
    b.tube(lamp, p + .761 * Z, p + .829 * Z, .091, 20);
  }
  for (double x : {-.5, 55.}) {
    for (int j = -2; j <= 2; j++)
      b.box(safety, {x + j * 1.415, 8.47, .047}, {.174, 1.89, .012}, 0,
            glm::dmat3(glm::rotate(Matrix(1), .48, Z)));
  }
  for (double x : {-4.6, 5.2}) {
    b.box(gold, {x, 5.12, .019}, {8.5, .123, .016});
    for (double side : {-1., 1.})
      b.box(gold, {x + 4.18 * side, 5.87, .018}, {.121, 1.53, .014});
  }
  for (int j = -5; j <= 5; j++)
    b.box(safety, {j * .795, 5.974, .025}, {.169, 1.515, .015}, 0,
          glm::dmat3(glm::rotate(Matrix(1), -.47, Z)));
  for (double x : {-4.5, 2.45, 10.84, 32., 48., 61.}) {
    V p{x, 8.94, .037};
    b.tube(inox, p, p + .903 * Z, .072, 20);
    b.tube(navy, p + .511 * Z, p + .66 * Z, .075, 20);
    b.tube(amber, p + .763 * Z, p + .806 * Z, .074, 20);
  }
  // Street-level garden bordering the academic forecourt.
  for (double x : {-14., 13., 34., 74., 126.}) {
    auto p = V(x, 11., .034);
    b.box(curb, p + .247 * Z, {3.92, 1.73, .494}, .067);
    b.box(wood, p + .499 * Z, {4.01, 1.79, .077}, .032);
    b.box({{.063, .138, .045}, Surface::Orchard}, p + .733 * Z,
          {3.71, 1.57, .492}, .199);
    for (int i = 0; i < 58; i++) {
      double t = double(i);
      auto v = p + V(1.62 * sin(t * 1.81), .599 * cos(t * 2.375), .952);
      b.tube({{.123, .293, .054}}, v, v + .187 * Z + .139 * X * sin(5 * t),
             .033, 7);
      shop::dome(b, i % 3 == 0 ? red : ivory,
                 v + .157 * Z + .119 * X * sin(5 * t), .079, .077);
    }
  }
  for (int k = 0; k < 13; k++) {
    auto x = 8. + k * 6.8;
    b.box(safety, {x, -7.9, .043}, {6.54, .162, .011});
    b.box(curb, {x, -18.9, .31}, {6.76, .57, .566}, .037);
    for (int i = 0; i < 5; i++)
      b.box(wood, {x, -19.08 + i * .097, .617}, {6.71, .084, .076}, .023);
  }
  // A sealed two-way bike path alongside vegetated drainage beds.
  b.box({{.235, .058, .042}, Surface::Epoxy}, {54., -16.11, .044},
        {180., 3.33, .015});
  for (double s : {-1., 1.})
    b.box(ivory, {54., -16.11 + s * 1.517, .062}, {180., .104, .01});
  for (int i = 0; i < 45; i++)
    b.box(ivory, {-34. + i * 4, -16.11, .067}, {1.42, .117, .012});
  for (double x : {-20., 17., 36., 55., 74., 93., 112., 131.}) {
    b.box(curb, {x, -26., -.02}, {18.77, 12.46, .178}, .072);
    b.box({{.161, .319, .056}, Surface::Orchard}, {x, -26., .078},
          {18.24, 12.01, .024});
    for (double y : {-20.64, -31.46})
      b.box({{.044, .147, .027}, Surface::Orchard}, {x, y, .43},
            {17.33, .91, .71}, .192);
  }
  metreChart(b, Surface::Orchard, FieldFinish::Grass);
  for (int i = 0; i < 7; i++) {
    double x = 20. + 1.14 * i;
    auto p = V(x, -10.33, .035);
    for (double s : {-1., 1.})
      b.tube(inox, p + s * .46 * Y, p + s * .46 * Y + .786 * Z, .047);
    b.tube(inox, p + .46 * Y + .786 * Z, p - .46 * Y + .786 * Z, .047);
    if (i == 2 || i == 5)
      continue;
    p += .168 * X;
    auto paint = i % 2 ? teal : safety;
    V seat = p + V(0, -.18, .961), head = p + V(0, .55, .914),
      pedal = p + V(0, -.061, .318);
    for (double s : {-.581, .581}) {
      V axle = p + V(0, s, .348);
      rim(b, black, axle, X, .319, .029, 28);
      for (int k = 0; k < 9; k++)
        b.tube(inox, axle, axle + .31 * radial(X, k * 2 * pi / 9), .007, 6);
      b.tube(paint, axle, s > 0 ? head : seat, .028);
      b.tube(paint, axle, pedal, .022);
    }
    b.tube(paint, seat, head, .022);
    b.tube(paint, seat, pedal, .023);
    b.tube(paint, head, pedal, .026);
    b.tube(steel, head, head + .196 * Z, .028);
    b.tube(black, head + .196 * Z - .29 * X, head + .196 * Z + .29 * X, .031);
    b.box(black, seat, {.18, .316, .068}, .032);
  }
  kiosk = b.finish();
  // Mark out the employee parking court and leave a continuous footway
  // between the nose stops and the road.
  b.box({{.088, .084, .078}, Surface::Asphalt}, {306, -15.04, .031},
        {53., 7., .021});
  for (int j = 0; j < 17; j++) {
    double x = 281.44 + 3.06 * j;
    b.box(ivory, {x, -15.7, .057}, {.112, 5.41, .018});
    if (j == 16)
      break;
    b.box(black, {x + 1.53, -13.318, .124}, {1.66, .18, .157}, .041);
    for (double d : {-.47, .47})
      b.box(gold, {x + 1.53 + d, -13.318, .124}, {.36, .191, .164}, .029);
  }
  b.box(ivory, {306, -11.65, .053}, {52.97, .091, .009});
  metreChart(b, Surface::Asphalt, FieldFinish::Runway);
  parking = b.finish();
  b.panel(glass, {186, 28.95, .058}, 35.73 * X, 29.64 * Y);
  for (auto &v : b.layers.at(Surface::Glass).vertices) {
    v.metalRough.x = -33;
    v.uv = Point(v.position);
  }
  floorGloss = b.finish();
  for (double side : {1., -1.}) {
    b.patch({{.236, .292, .269}, Surface::Stone}, 214, 28, Z,
            [&](double u, double v) {
              double x = (u - .5) * 7000;
              double h = 241 + 80 * sin(x * .011 + 3 * v) +
                         45 * sin(x * .024 + 6 * v) + 75 * cos(x * .003) +
                         17 * sin(x * .037 + 132 * v);
              return V(x, side * (1440 + 1390 * v),
                       h * pow(sin(v * pi), 1.4) - 42.);
            },
            {180, 39});
  }
  b.patch({{.071, .151, .198}, Surface::Coat}, 92, 72, Z,
          [](double u, double v) {
            return V(467 + 2000 * u, -1920. + v * 3840,
                     -2.5 + .248 * sin(u * 621. + v * 221.));
          });
  terrain = b.finish();
  b.box(navy, {0, 0, .58}, {1.256, .733, 1.16}, .062);
  b.box(teal, {0, 0, 1.15}, {1.29, .811, .13}, .024);
  b.box(wood, {0, 0, 1.41}, {.64, .457, .39}, .021);
  b.box(ivory, {0, 0, 1.618}, {.244, .188, .028});
  for (int i = 0; i < 16; i++)
    b.box(black, {-.042 + .006 * i, 0, 1.634}, {.0017, .084, .005});
  parcel = b.finish();
  parcel.push_back(placard(U"PICK UP", {0, -.368, .838}, 1.01 * X, .225));
}
CivicModels::CivicModels() {
  institutions();
  publicWay();
  cleanHall(*this);
  character::Model citizen;
  for (unsigned i = 0; i < people.size(); ++i) {
    auto p = character::randomize(782 + i);
    auto avatar = xiangzhou::avatar(
        citizen, p, {.35f + 1.26f * i, i == 1 ? .4f : 0.f, i == 2});
    for (auto &part : avatar.parts)
      people[i].push_back({part.mesh, part.material});
  }
  quay = quayside();
  mill = steelworks();
  dock = drydock();
  frame = constructionSite();
  truck = roadHauler();
  std::clog << "[Civic meshes] hospital=" << triangles(hospital)
            << " school=" << triangles(school) << " fire=" << triangles(fire)
            << " foundry=" << triangles(mill) << " drydock=" << triangles(dock)
            << " construction=" << triangles(frame) << " lab=" << triangles(lab)
            << " island=" << triangles(cell) << " forklift=" << triangles(fork)
            << " truck=" << triangles(truck)
            << " rescue=" << triangles(appliance)
            << " ambulance=" << triangles(van) << " quay=" << triangles(quay)
            << " promenade=" << triangles(kiosk)
            << " parking=" << triangles(parking) << " people="
            << triangles(people[0]) + triangles(people[1]) +
                   triangles(people[2])
            << " street=" << triangles(street) << '\n';
}
} // namespace omg::industrial
