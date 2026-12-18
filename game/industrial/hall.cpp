#include "game/industrial/models.hpp"
namespace omg::industrial {
namespace {
void structure(Tooling &b, const architecture::Room &room) {
  double w = room.width * .5 - .372, d = room.depth;
  int bays = int(std::ceil(d / 4.));
  for (int j = 0; j <= bays; j++) {
    double y = .43 + (d - .94) * j / bays;
    for (double s : {-1., 1.}) {
      double x = w * s;
      b.box(navy, {x, y, 2.866}, {.312, .032, 5.732});
      for (double a : {-.145, .145}) {
        b.box(navy, {x + a, y, 2.866}, {.025, .278, 5.732});
        for (double c : {-.164, .164})
          b.tube(silver, {x + a, y + c, .044}, {x + a, y + c, .083}, .024, 6);
      }
      b.box(steel, {x, y, .026}, {.469, .433, .052});
      b.box(navy, {x - s * .356, y, 3.87}, {.707, .302, .139});
      b.beam(navy, {x, y, 3.176}, {x - s * .618, y, 3.836}, .177, .096);
      b.beam(navy, {x, y, 4.47}, {x - s * .878, y, 5.13}, .196, .152);
      b.beam(navy, {x, y, 4.77}, {x - s * .48, y, 5.13}, .165, .239);
      b.tube(steel, {s * 3.33, y, 4.945}, {s * 3.33, y, 5.69}, .014);
    }
    for (double z : {5.116, 5.682})
      b.box(navy, {0, y, z}, {2 * w, .129, .131});
    for (int i = 0; i < 16; i++) {
      V p{-w + 2 * w * i / 16, y, 5.116 + .566 * (i % 2)};
      b.beam(steel, p, p + V{w / 8, 0, i % 2 ? -.566 : .566}, .065, .071);
    }
    for (double x : {-2.04, 0., 2.04}) {
      b.box(steel, {x, y, 4.935}, {1.621, .272, .087}, .019);
      for (double t : {-.066, .066})
        b.box(lamp, {x, y + t, 4.887}, {1.574, .108, .03}, .011);
      for (double t : {-.53, .53})
        b.tube(steel, {x + t, y, 4.96}, {x + t, y, 5.071}, .009);
    }
  }
  for (double x = -w + .3; x < w; x += 1.1)
    b.box(steel, {x, d * .5, 5.749}, {.074, d, .085});
  for (double s : {-1., 1.}) {
    double x = w - .54;
    b.box(navy, {s * x, d * .5, 4.045}, {.228, d, .23});
    b.box(silver, {s * x, d * .5, 4.185}, {.082, d, .051});
    b.tube(silver, {3.33 * s, .12, 4.975}, {3.33 * s, d - .19, 4.975}, .241,
           32);
    b.patch(steel, int(d * 96), 1, Z, [&](double u, double v) {
      double a = u * 2 * pi * d / .47;
      return V{s * 3.33 + .244 * std::sin(a), .12 + (d - .34) * u + .019 * v,
               4.975 + .244 * std::cos(a)};
    });
    for (double y = .45; y < d - .1; y += 1.77)
      b.tube(steel, {3.33 * s, y, 4.975}, {3.33 * s, y + .036, 4.975}, .255,
             28);
    for (double a : {-.152, .152})
      b.box(steel, {4.46 * s + a, d * .5, 4.861}, {.035, d, .088});
    for (double y = .36; y < d - .19; y += .18)
      b.box(steel, {4.46 * s, y, 4.829}, {.32, .03, .029});
    for (int j = 0; j < 3; j++)
      b.tube(j == 1 ? orange : rubber, {4.46 * s + .058 * j, .27, 4.881},
             {4.46 * s + .058 * j, d - .2, 4.881}, .024);
  }
  double y = 9.645;
  b.box(gold, {0, y, 4.479}, {2 * w - .62, .421, .452}, .033);
  for (double z : {4.264, 4.69})
    b.box(gold, {0, y, z}, {2 * w - .598, .543, .051});
  for (double x = -w + .6; x < w - .36; x += 1.272)
    b.box(steel, {x, y - .22, 4.475}, {.028, .04, .418});
  b.box(steel, {1.638, y, 4.17}, {.754, .704, .239}, .03);
  for (double x : {1.575, 1.706})
    b.tube(black, {x, y, 4.137}, {x, y, 3.498}, .012);
  b.box(gold, {1.641, y, 3.541}, {.245, .131, .231}, .055);
  b.bend(black, {1.65, y, 3.481}, {1.574, y, 3.143}, {1.764, y, 3.333}, .023);
}
void equipment(Tooling &b, const architecture::Room &room) {
  for (double s : {-1., 1.}) {
    // Service risers and the isolator bank on the far wall.
    double back = room.depth - .194;
    for (double x = 1.92; x < room.width * .45; x += 1.05) {
      b.box({{.423, .459, .465}}, {x * s, back - .234, 1.12},
            {1.028, .46, 2.179}, .023);
      b.box({{.65, .68, .685}}, {x * s, back - .477, 1.127},
            {.911, .043, 2.096}, .014);
      b.panel(sheet(Surface::Warning), {x * s, back - .501, 1.758}, .636 * X,
              .11 * Z);
      for (int j = 0; j < 7; j++)
        b.box(navy, {x * s, back - .51, .42 + j * .05}, {.602, .023, .023});
      b.tube(steel, {x * s, back - .24, 2.184}, {x * s, back - .24, 4.285},
             .05);
    }
    if (s > 0)
      for (int j = 0; j < 4; j++)
        b.tube(j == 1 ? orange : steel,
               {-.47 * room.width, back - .17, 3.26 + .151 * j},
               {.47 * room.width, back - .17, 3.26 + .151 * j}, .048);
    double x = s * 4.8;
    for (int i = 0; i < 3; i++) {
      double y = 5.4 + i * 2.29;
      for (double t : {-.651, .651}) {
        b.box(blue, {x + t, y, 1.684}, {.081, .094, 3.368});
        b.box(orange, {x + t, y, .067}, {.199, .221, .134});
      }
      for (int j = 0; j < 5; j++)
        b.beam(steel, {x - .64, y, .11 + j * .636},
               {x + .64, y, .746 + j * .636}, .039, .044);
    }
    for (int j = 0; j < 4; j++)
      for (double t : {-.638, .638}) {
        double z = .194 + .94 * j;
        b.box(orange, {x + t, 7.688, z}, {.091, 4.654, .105});
        for (int k = 0; k < 4; k++)
          b.box(ivory, {x + t - .05 * s, 5.96 + k * 1.127, z},
                {.014, .216, .059});
      }
    double q = s * (room.width / 2 - .399);
    b.box(steel, {q, 3.16, 1.086}, {.45, 1.782, 2.17}, .041);
    for (double dy : {-.415, .415}) {
      b.box(ivory, {q - s * .239, 3.16 + dy, 1.09}, {.048, .809, 2.041}, .015);
      b.panel(sheet(Surface::Warning), {q - s * .265, 3.16 + dy, 1.534},
              -s * .52 * Y, .09 * Z);
      for (double z : {.824, .875, .926, .977})
        b.box(steel, {q - s * .269, 3.16 + dy, z}, {.015, .567, .021});
    }
    for (int j = 0; j < 4; j++)
      b.tube(steel, {q, 2.541 + .136 * j, 2.146}, {q, 2.541 + .136 * j, 4.164},
             .034);
    V p{q, 1.861, .316};
    b.tube(red, p, p + .52 * Z, .107, 22);
    b.tube(ivory, p + .23 * Z, p + .351 * Z, .109, 22);
    b.tube(black, p + .52 * Z, p + .631 * Z, .053);
    b.bend(rubber, p + .573 * Z, p + .766 * Z + .381 * Y,
           p + .15 * Z + .177 * Y, .019);
  }
  auto qc = room.furniture[8].center;
  for (double x : {-1.041, 1.041})
    for (double y : {-.365, .365})
      b.box(steel, V(qc, .44) + V{x, y, 0}, {.068, .068, .88});
  b.box(silver, {qc, .881}, {2.29, .977, .078}, .017);
  b.box(navy, {qc, 1.09}, {.681, .495, .346}, .03);
  b.panel(sheet(Surface::Ready), {qc.x, qc.y - .25, 1.093}, .566 * X, .271 * Z);
}
void fence(Tooling &b, V a, V end) {
  double length = glm::distance(a, end);
  auto u = (end - a) / length, v = glm::cross(u, Z);
  int n = int(std::ceil(length / 1.61));
  for (int i = 0; i <= n; i++) {
    V p = a + u * (length * i / n);
    b.box(gold, p + Z * .917, {.061, .061, 1.834});
    b.box(steel, p + Z * .018, {.148, .148, .036});
    for (double s : {-1., 1.})
      b.tube(silver, p + .054 * v + s * .049 * u,
             p + .054 * v + s * .049 * u + .047 * Z, .013, 6);
  }
  for (double z : {.144, 1.758})
    b.beam(black, a + z * Z, end + z * Z, .041, .038);
  b.patch({{.008, .011, .013}, Surface::Wire}, 1, 1, v,
          [&](double x, double y) {
            return a + (end - a) * x + Z * (.145 + 1.616 * y);
          },
          {length, 1.616});
}
void fixture(Tooling &b, const architecture::Block &stand) {
  auto p = V(stand.center, 0.);
  double h = stand.height;
  for (double s : {-1., 1.}) {
    for (double t : {-1., 1.}) {
      V q = p + V{.313 * s, .29 * t, 0};
      b.box(navy, q + Z * (h * .5), {.079, .079, h});
      b.tube(steel, q, q + .044 * Z, .065);
      b.tube(silver, q + h * Z, q + (h + .043) * Z, .013);
    }
    b.beam(steel, p + V{.309 * s, -.31, .25}, p + V{.309 * s, .31, .25}, .063,
           .073);
    V q = p + V{.254 * s, -.092, h};
    b.box(steel, q + Z * .027, {.094, .213, .054}, .008);
    b.tube(silver, q + Z * .036, q + Z * .113, .029);
    b.tube(steel, q + Z * .087, q + Z * .087 + .123 * Y, .023);
    b.tube(blue, q + .091 * Z + .117 * Y, q + .191 * Z + .215 * Y, .017);
    b.tube(silver, q - .065 * X * s, q - .065 * X * s + .049 * Z, .02);
    b.bend(blue, q + .062 * Y, q + .551 * Y - .028 * Z, p + V{0, .376, .29},
           .009);
  }
  b.box(black, p + Z * (h - .062), {.797, .753, .083});
  for (int i = -5; i <= 5; i++)
    b.box(silver, p + V{i * .073, 0, h - .014}, {.062, .741, .027}, .004);
  b.box(steel, p + V{0, -.271, .328}, {.381, .137, .174}, .015);
  for (int i = -3; i <= 3; i++) {
    V q = p + V{i * .047, -.34, .336};
    b.tube(silver, q, q - .026 * Y, .016, 6);
    b.bend(i % 2 ? blue : rubber, q - .026 * Y, q - .205 * Z - .1 * Y,
           q + .26 * Y - .093 * Z, .008);
  }
}
} // namespace
void Models::cell(Tooling &b, const architecture::Room &r) {
  structure(b, r);
  equipment(b, r);
  for (double s : {-1., 1.}) {
    b.box(gold, {s * 3.47, 7.69, .006}, {.068, 5.941, .012});
    b.box({{.056, .244, .123}, Surface::Epoxy}, {s * 3.817, 7.69, .005},
          {.607, 5.941, .01});
  }
  b.box({{.097, .318, .177}, Surface::Epoxy}, {0, 1.541, .005},
        {2.21, 3.065, .01});
  for (double s : {-1., 1.})
    b.box(gold, {s * 1.122, 1.541, .007}, {.067, 3.074, .014});
  b.box(gold, {0, 4.785, .009}, {6.908, .228, .018});
  for (int i = 0; i < 29; i++)
    b.patch(black, 1, 1, Z, [&](double u, double v) {
      return V{-3.438 + i * .235 + .117 * u + .143 * v, 4.671 + .228 * v, .021};
    });
  for (int i = 0; i < 5; i++) {
    auto &f = r.furniture[i];
    V p{f.center, 0};
    V u = f.half.x > f.half.y ? X * f.half.x : Y * f.half.y;
    fence(b, p - u, p + u);
  }
  Tooling slide;
  for (double x : {-.747, -.053})
    slide.box(gold, {x, 5.116, .943}, {.045, .048, 1.61});
  for (double z : {.145, 1.741})
    slide.box(black, {-.4, 5.116, z}, {.739, .052, .046});
  slide.patch({{.008, .011, .013}, Surface::Wire}, 1, 1, -Y,
              [](double u, double v) {
                return V{-.74 + .68 * u, 5.116, .146 + v * 1.593};
              },
              {.68, 1.593});
  slide.tube(steel, {-.128, 5.067, .828}, {-.128, 5.067, 1.135}, .016);
  for (double z : {.828, 1.135})
    slide.tube(steel, {-.128, 5.067, z}, {-.052, 5.115, z}, .012);
  gate = slide.finish();
  b.box(charcoal, {-.798, 4.94, 1.15}, {.108, .116, .243}, .01);
  b.box(amber, {-.798, 4.878, 1.16}, {.065, .018, .063});
  for (size_t i = 10; i < r.furniture.size(); i++)
    fixture(b, r.furniture[i]);
}
} // namespace omg::industrial
