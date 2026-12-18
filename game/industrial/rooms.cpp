#include "game/industrial/models.hpp"
#include "game/runtime/home_primitives.hpp"
namespace omg::industrial {
namespace decor {
using city::home::Finish;
using city::home::detail::Builder;
using city::home::detail::Paint;
constexpr Paint teal{{.03, .18, .18}}, orange{{.68, .32, .1}},
    gold{{.84, .48, .12}}, white{{.7, .71, .69}}, rubber{{.02, .02, .02}},
    lamp{{.93, .89, .78}, Finish::Luminous};

constexpr Paint wood{{.39, .19, .082}, Finish::Oak},
    linen{{.23, .42, .46}, Finish::Linen},
    stone{{.39, .41, .42}, Finish::Stone};
void residence(Builder &b, const architecture::Room &room) {
  auto &objects = room.furniture;
  const auto bed = objects[0].center;
  b.trim({bed, .24}, {1.82, 2.14, .45}, wood);
  b.trim({bed, .51}, {1.79, 2.1, .19}, white);
  b.trim({bed.x, bed.y - .32, .62}, {1.83, 1.43, .12}, linen);
  b.trim({bed.x, bed.y + 1.04, .66}, {1.91, .11, 1.19}, wood);
  for (double side : {-1., 1.})
    b.trim({bed.x + .42 * side, bed.y + .67, .68}, {.65, .49, .17},
           {{.95, .86, .66}, Finish::Linen});
  auto seat = objects[1].center;
  b.trim({seat, .24}, {1.14, 2.88, .44}, linen);
  b.trim({seat.x + .46, seat.y, .60}, {.24, 2.85, .68}, linen);
  for (int i = -1; i <= 1; ++i) {
    b.trim({seat.x - .09, seat.y + i * .89, .47}, {.94, .86, .16},
           {{.34, .53, .51}, Finish::Linen});
    b.trim({seat.x + .25, seat.y + i * .89, .68}, {.25, .71, .36},
           i ? linen : gold);
  }
  b.trim({0, 2.32, .012}, {2.44, 2.54, .018}, {{.43, .21, .11}, Finish::Rug});
  for (int i = 0; i < 7; ++i)
    b.trim({0, 1.21 + i * .085, .024}, {2.28, .033, .008}, white);
  auto table = objects[2].center;
  b.trim({table, .40}, {1.95, .62, .80}, wood);
  for (double x : {-3.05, -2.42, -1.79})
    b.trim({x, 1.19, .44}, {.604, .035, .66}, white);
  b.trim({table, .825}, {2.04, .69, .055}, stone);
  b.tube({-2.85, .92, .85}, {-2.85, .92, 1.14}, .11, .16, teal);
  for (int i = 0; i < 12; ++i)
    b.tube({-2.85, .92, 1.09},
           {-2.85 + .28 * std::sin(i * 1.), .92 + .27 * std::cos(i * 1.),
            1.4 + .15 * std::cos(i * 1.)},
           .05, .004, linen);
  b.trim({objects[3].center, .95}, {2.2, .84, 1.9}, wood);
  for (double x : {-2.46, 2.45}) {
    b.trim({x, .108, 1.92}, {1.38, .06, 1.03}, wood);
    b.trim({x, .15, 1.92}, {1.25, .04, .87}, {{.79, .65, .45}, Finish::Paper});
    for (int i = -2; i <= 2; ++i)
      b.trim({x + i * .193, .18, 1.9},
             {.16, .02, .3 + .21 * std::cos(double(i))}, i % 2 ? teal : orange);
  }
  b.rod({.14, 1.48, 2.64}, {.14, 1.48, 3.1}, .012, rubber);
  b.tube({.14, 1.48, 2.52}, {.14, 1.48, 2.76}, .36, .16, wood, 24);
  b.trim({.14, 1.48, 2.51}, {.39, .39, .04}, lamp);
}
} // namespace decor
namespace {
void shelter(Tooling &b) {
  b.box({{.54, .53, .49}, Surface::Tile}, {0, .978, -.08}, {12, 3.32, .16});
  b.box({{.61, .59, .55}, Surface::Concrete}, {0, -.72, -.065}, {12, .15, .14},
        .011);
  for (double x : {1.56, 3.536, 5.512}) {
    b.box(steel, {x, 2.04, .047}, {.22, .24, .094}, .019);
    b.box(silver, {x, 2.04, 1.265}, {.093, .12, 2.49}, .018);
    b.beam(silver, {x, .089, 2.595}, {x, 2.32, 2.47}, .092, .106);
    b.tube(steel, {x, 2.04, 2.035}, {x, 1.24, 2.531}, .018);
  }
  for (double y : {.1, 2.31})
    b.box(steel, {3.54, y, 2.6 - y * .056}, {4.49, .061, .085});
  for (double x : {2.55, 4.526}) {
    b.panel(glass, {x, 2.052, 1.31}, 1.934 * X, 2.25 * Z);
    b.panel(glass, {x, 1.19, 2.593}, 1.973 * X, 2.4 * Y - .135 * Z);
    for (double z : {.96, 1.03})
      b.box(ivory, {x, 2.043, z}, {1.899, .005, .017});
  }
  b.panel(glass, {5.55, 1.317, 1.305}, 1.45 * Y, 2.228 * Z);
  b.tube(silver, {5.553, .59, .18}, {5.553, .59, 2.508}, .026);
  b.box(charcoal, {2.19, 1.859, 1.28}, {.939, .139, 2.005}, .048);
  for (double s : {-1., 1.})
    b.panel(sheet(Surface::Map), {2.19, 1.859 + s * .071, 1.28}, -s * .837 * X,
            1.852 * Z);
  // A narrow return panel also serves approaching passengers.
  b.box(navy, {1.647, 1.56, 1.288}, {.121, .87, 2.023}, .043);
  b.panel(sheet(Surface::Map), {1.583, 1.56, 1.288}, -.784 * Y, 1.867 * Z);
  for (double x : {3.039, 4.127, 5.214}) {
    b.box(steel, {x, 1.535, .219}, {.063, .305, .438});
    b.bend(silver, {x, 1.297, .432}, {x, 1.218, .821}, {x, 1.759, .653}, .023);
  }
  for (int i = 0; i < 25; i++) {
    double t = i / 24., a = glm::smoothstep(.39, .693, t) * 1.41;
    b.box(silver,
          {4.125, 1.23 + .973 * std::min(.525, t) + .051 * t,
           .443 + .941 * std::max(t - .501, 0.)},
          {2.39, .032, .021}, 0,
          {X, Y * std::cos(a) + Z * std::sin(a),
           Z * std::cos(a) - Y * std::sin(a)});
  }
  V p{1.926, .852, 0};
  b.tube(steel, p, p + .71 * Z, .213, 28);
  b.tube(black, p + .71 * Z, p + .78 * Z, .218, 32);
  for (int i = 0; i < 26; i++) {
    double a = i * 2 * pi / 26;
    V q = p + .209 * (X * std::sin(a) + Y * std::cos(a));
    b.tube(silver, q + Z * .063, q + Z * .688, .011, 6);
  }
  b.tube(silver, p + .83 * Z, p + .89 * Z, .238, 28);
  b.tube(silver, p + .184 * X + .64 * Z, p + .184 * X + .863 * Z, .016);
}
void yard(Tooling &b, const architecture::Room &r) {
  double w = r.width * .5;
  auto slab = [&](Finish f, double x, double span, double lo, double hi,
                  double z, double tile) {
    b.patch(f, 1, 1, Z,
            [&](double u, double v) {
              double y = std::lerp(lo, hi, v);
              return V{x + (u - .5) * span, y, r.floor({0, y}) + z};
            },
            {span / tile, (hi - lo) / tile});
  };
  if (!r.workshop) {
    slab({{.477, .48, .44}, Surface::Tile}, 0, 2 * w, -r.approach, -.088, .004,
         .856);
  }
  if (r.workshop) {
    slab({{.86, .87, .89}, Surface::Asphalt}, 0, w * 2, -r.approach, -.08, .006,
         2.);
    slab({{.58, .58, .56}, Surface::Tile}, r.bayX, 4.9, -r.approach * .68,
         -.089, .012, 1.52);
    for (int j = 0; j < 7; j++)
      slab(ivory, -.9 + j * .3, .174, -r.approach * .66, -r.approach * .39,
           .026, 1.);
  }
  slab(r.workshop ? Finish{{.082, .312, .198}, Surface::Epoxy}
                  : Finish{{.61, .585, .536}, Surface::Tile},
       0, 2.19, -r.approach, -.01, .017, .623);
  for (double s : {-1., 1.}) {
    slab(r.workshop ? gold : steel, 1.09 * s, .072, -r.approach, -.015, .023,
         1.);
    slab({{.59, .564, .54}, Surface::Concrete}, 1.18 * s, .112,
         -r.approach + 2.69, -.02, .035, 1.);
  }
}
void entrance(Tooling &b, Tooling &door, bool factory) {
  Finish frame = factory ? navy : Finish{{.19, .104, .066}, Surface::Wood};
  for (double s : {-1., 1.}) {
    b.box(frame, {s * .9, 0, 1.161}, {.104, .232, 2.322}, .009);
    b.box(silver, {s * .851, 0, 1.155}, {.014, .235, 2.31});
    b.box(steel, {s * 1.26, -.789, 2.633}, {.07, 1.45, .101});
    b.tube(steel, {s * 1.26, -1.419, 2.688}, {s * 1.26, -.123, 3.029}, .017);
    b.box(navy, {s * 1.575, -.19, 1.89}, {.191, .152, .29}, .043);
    b.box(lamp, {s * 1.575, -.208, 1.815}, {.196, .161, .074}, .022);
  }
  b.box(frame, {0, 0, 2.369}, {1.904, .233, .096}, .008);
  b.box(silver, {0, 0, .013}, {1.704, .269, .025});
  b.panel(glass, {0, -.802, 2.69}, 2.77 * X, 1.408 * Y);
  b.box(steel, {0, -1.508, 2.654}, {2.796, .068, .092});
  if (factory) {
    door.panel(glass, {0, 0, 1.177}, 1.614 * X, 2.211 * Z);
    for (double s : {-1., 1.}) {
      door.box(navy, {s * .797, 0, 1.177}, {.103, .076, 2.288});
      door.box(navy, {0, 0, 1.177 + s * 1.081}, {1.5, .073, .124});
      door.tube(silver, {-.72, .074 * s, 1.091}, {.72, .074 * s, 1.091}, .024);
      for (double x : {-.696, .696})
        door.box(navy, {x, .052 * s, 1.091}, {.088, .071, .093});
    }
    b.box(black, {1.123, -.162, 1.274}, {.139, .082, .231}, .019);
    for (int i = 0; i < 12; i++)
      b.box(i == 11 ? amber : steel,
            {1.092 + (i % 3) * .032, -.208, 1.324 - i / 3 * .031},
            {.023, .016, .021});
  } else {
    door.box(wood, {0, 0, 1.17}, {1.699, .083, 2.28}, .017);
    for (double s : {-1., 1.}) {
      for (int i = 0; i < 9; i++)
        door.box({{.48 + .021 * (i % 3), .244, .112}, Surface::Wood},
                 {-.736 + i * .184, s * .046, 1.174}, {.181, .013, 2.219},
                 .005);
      door.box(steel, {.661, s * .057, 1.072}, {.084, .017, .351}, .006);
      door.tube(silver, {.658, .084 * s, 1.103}, {.455, .084 * s, 1.103}, .018);
      door.tube(steel, {0, .05 * s, 1.578}, {0, .065 * s, 1.578}, .019, 20);
    }
  }
}
void facade(Tooling &b, const architecture::Room &r) {
  double w = r.width * .5, x = r.bayX;
  auto panel = [&](double a, double e, double lo, double hi, Finish m) {
    b.box(m, {(a + e) / 2, 0, (lo + hi) / 2}, {e - a, .222, hi - lo});
  };
  auto wall = [&](double a, double e) {
    panel(a, e, 0, 1.8, {{.51, .522, .533}, Surface::Concrete});
    panel(a, e, 1.8, 3.79, {{.67, .71, .73}, Surface::Rib});
    for (double i = a + 1.; i < e; i += 1.37)
      b.box(charcoal, {i, -.115, .89}, {.009, .012, 1.78});
    b.beam(silver, {a, -.137, 1.804}, {e, -.137, 1.804}, .112, .041);
  };
  for (double s : {-1., 1.}) {
    double a = s < 0 ? -w : .91, e = s < 0 ? -.91 : w;
    if (s * x > 0) {
      wall(a, x - 1.62);
      wall(x + 1.62, e);
    } else
      wall(a, e);
  }
  panel(-.91, .91, 2.412, 3.79, {{.67, .71, .73}, Surface::Rib});
  panel(-w, w, 3.79, 4.61, navy);
  panel(-w, w, 5.516, 5.98, navy);
  b.panel(glass, {0, 0, 5.063}, r.width * X, .906 * Z);
  for (double i = -w; i < w; i += 1.16)
    b.box(charcoal, {i, 0, 5.064}, {.061, .171, .913});
  b.box(steel, {0, 0, 5.991}, {r.width + .2, .38, .095});
  b.box(black, {0, -.153, 4.201}, {6.52, .12, .742}, .037);
  b.panel(sheet(Surface::Sign), {0, -.217, 4.204}, 6.445 * X, .703 * Z);
  for (double s : {-1., 1.}) {
    for (double i = 5.919; i < w; i += 3.6)
      b.box(steel, {i * s, -.151, 2.925}, {.18, .191, 5.85});
    double q = s * (w - .31);
    b.tube(silver, {q, -.267, .216}, {q, -.267, 5.923}, .069, 18);
    for (double z : {.45, 2.46, 4.53}) {
      b.tube(steel, {q, -.267, z}, {q, -.267, z + .054}, .078);
      b.box(steel, {q, -.184, z}, {.122, .17, .045});
    }
    b.box(charcoal, {s * 3.768, 1.1, 6.284}, {1.647, 1.263, .867}, .087);
    for (int i = 0; i < 9; i++)
      b.box(silver, {s * 3.768, .452, 6.017 + i * .071}, {1.517, .049, .035});
  }
  for (int i = 0; i < 8; i++) {
    double z = (i + .5) * 3.79 / 8;
    b.box(charcoal, {x, .005, z}, {3.246, .113, .47375});
    for (int j = -1; j <= 1; j++)
      b.box({{.382, .415, .437}}, {x, -.07, z + j * .126}, {3.2, .013, .013});
    b.box({{.539, .565, .592}}, {x, -.054, z}, {3.23, .023, .45}, .01);
    if (i == 4)
      for (int j = -1; j <= 1; j++) {
        b.box(black, {x + j * .994, -.077, z}, {.824, .049, .311}, .024);
        b.box(tint, {x + j * .994, -.098, z}, {.755, .033, .249}, .016);
      }
  }
  b.box(steel, {x, -.172, 3.747}, {3.608, .165, .218});
  for (double s : {-1., 1.}) {
    b.box(black, {x + s * 1.634, -.106, 1.85}, {.132, .276, 3.7});
    b.box(rubber, {x + s * 1.55, -.201, .487}, {.208, .383, .663}, .043);
    for (double q : {x + s * 1.862, 1.41 * s}) {
      V p{q, -.887, .027 + r.floor({q, -.887})};
      b.tube(steel, p, p + .064 * Z, .142);
      b.tube(gold, p + .064 * Z, p + 1.087 * Z, .084, 24);
      for (int j = 0; j < 3; j++)
        b.patch(black, 24, 1, -X, [&](double u, double v) {
          double t = 2 * pi * u;
          return p + V{.086 * std::cos(t), .086 * std::sin(t),
                       .35 + j * .237 + v * .088 + .055 * std::sin(t)};
        });
    }
  }
  b.box(steel, {x + std::copysign(2., x), -.195, 1.316}, {.332, .219, .518},
        .015);
  b.panel(sheet(Surface::Warning), {x + std::copysign(2., x), -.307, 1.362},
          .304 * X, .079 * Z);
}
} // namespace
void Models::rooms(const Commute &game) {
  for (int k = 0; k < 2; k++) {
    auto &r = game.site.rooms[k];
    double w = r.width / 2, d = r.depth, h = k ? 5.8 : 3.05;
    Tooling b, door, stop;
    b.box(k ? Finish{{.56, .56, .535}, Surface::Epoxy} : wood,
          {0, d * .5, -.126}, {2 * w, d, .252});
    b.box(k ? Finish{{.75, .76, .76}, Surface::Rib} : ivory,
          {0, d * .5, h + .121}, {2 * w + .4, d + .4, .242});
    b.box(ivory, {0, d - .092, h * .5}, {2 * w, .184, h});
    for (double s : {-1., 1.}) {
      double x = s * (w - .09), lower = k ? 3.866 : 1.226;
      b.box(ivory, {x, d * .5, lower / 2}, {.18, d, lower});
      b.box(navy, {x, d * .5, h - .128}, {.18, d, .256});
      b.panel(glass, {x, d * .5, (h - .256 + lower) * .5}, d * Y,
              (h - .256 - lower) * Z);
      for (double y = .14; y < d; y += 1.36)
        b.box(steel, {x, y, h * .5}, {.191, .071, h});
    }
    if (k) {
      facade(b, r);
      cell(b, r);
    } else {
      auto m = std::make_shared<Mesh>();
      city::home::detail::Builder builder{*m};
      decor::residence(builder, r);
      m->finalize();
      furniture = m;
      for (double s : {-1., 1.})
        b.box(ivory, {s * (w + .91) / 2, 0, h / 2}, {w - .91, .218, h});
      b.box(ivory, {0, 0, (h + 2.413) / 2}, {1.82, .218, h - 2.413});
    }
    entrance(b, door, k);
    yard(b, r);
    shelter(stop);
    shell[k] = b.finish();
    doors[k] = door.finish();
    auto panel = stop.routePanel(game.site.bus);
    stops[k] = stop.finish();
    stops[k].push_back(std::move(panel));
  }
}
} // namespace omg::industrial
