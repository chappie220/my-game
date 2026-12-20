#pragma once
#include "engine/settlement/furnishing_shapes.hpp"

namespace omg::city::home::craft {
constexpr Paint oak{{.37, .177, .068}, Finish::Oak, .43f},
    walnut{{.16, .064, .03}, Finish::Oak, .49f},
    maple{{.57, .335, .145}, Finish::Oak, .48f},
    cream{{.81, .74, .58}, Finish::Linen, .82f},
    canvas{{.63, .56, .44}, Finish::Linen, .85f},
    teal{{.032, .15, .158}, Finish::Linen, .77f},
    clay{{.52, .14, .06}, Finish::Ceramic, .53f},
    china{{.78, .78, .72}, Finish::Ceramic, .22f},
    porcelain{{.69, .69, .63}, Finish::Stone, .39f},
    brass{{.67, .38, .115}, Finish::Brass, .35f},
    steel{{.56, .61, .62}, Finish::Steel, .27f},
    iron{{.044, .048, .046}, Finish::Steel, .43f},
    ink{{.016, .025, .038}, Finish::Ceramic, .26f},
    pulp{{.75, .66, .47}, Finish::Paper, .85f};
constexpr std::array<Color, 6> pigments{
    Color{.045, .20, .19},  Color{.18, .28, .18},   Color{.46, .133, .063},
    Color{.06, .115, .204}, Color{.65, .318, .064}, Color{.58, .49, .37}};

inline Paint fabric(Id seed) {
  return {pigments[seed % pigments.size()], Finish::Linen, .81f};
}

// Seed affects palette and growth angles only, never furniture clearance.
inline void plant(const Maker &m, double scale, Id seed) {
  m.turn({},
         {{.122 * scale, 0},
          {.159 * scale, .245 * scale},
          {.174 * scale, .25 * scale},
          {.174 * scale, .277 * scale},
          {.15 * scale, .277 * scale},
          {.144 * scale, .243 * scale}},
         clay);
  constexpr Paint soil{{.045, .023, .018}, Finish::Stone, .97f};
  m.turn(Z * (.243 * scale), {{.144 * scale, 0}, {.148 * scale, .009 * scale}},
         soil);
  for (unsigned j = 0; j < 14; ++j) {
    auto angle = 2.4 * j + double(seed % 628) * .01;
    Vec dir{std::cos(angle), std::sin(angle), 0};
    Vec side = glm::cross(Z, dir);
    double f = j / 13.;
    auto root = scale * (.075 * dir + .25 * Z);
    auto node = scale * ((.126 - .101 * f) * dir + (.405 + .266 * f) * Z);
    auto tip = scale * ((.333 - .145 * f) * dir + (.352 + .656 * f) * Z);
    auto ridge = glm::mix(node, tip, .44) + Z * .052 * scale;
    m.rod(root, node, .005 * scale, {{.076, .153, .03}, Finish::Leaf, .7f});
    // The crease at the midrib catches light above a curved, drooping edge.
    for (double s : {-1., 1.}) {
      auto offset = side * (s * .084 * scale);
      auto a = glm::mix(node, tip, .32) + offset + Z * .017 * scale;
      auto b = glm::mix(node, tip, .68) + offset * .8 + Z * .019 * scale;
      Paint leaf{
          {.026f + .018f * float(f), float(.119 + .132 * f + .025 * s), .041},
          Finish::Leaf,
          .56f};
      auto t = glm::normalize(tip - node);
      auto n = glm::normalize(glm::cross(t, a - node)) * s;
      auto k = m.start();
      for (auto p : {node, a, b, tip, ridge})
        m.vertex(p, n, t,
                 {glm::dot(p - node, t), glm::dot(p - node, glm::cross(n, t))},
                 leaf);
      for (unsigned i = 0; i < 3; ++i) {
        if (s > 0)
          m.triangle(k + 4, k + i + 1, k + i);
        else
          m.triangle(k + 4, k + i, k + i + 1);
      }
    }
  }
}

inline void books(const Maker &m, unsigned count, Id seed) {
  double x = 0;
  for (unsigned k = 0; k < count; ++k) {
    auto key = derive(seed, 972, k);
    double w = .024 + .008 * (key % 4), h = .175 + .013 * ((key >> 4) % 7);
    Paint cover{pigments[(key >> 10) % pigments.size()], Finish::Paper, .72f};
    m.box({x + w * .5, 0, h * .5}, {w, .152, h}, cover);
    m.panel({x + w * .5, 0, h + .0006}, X * (w - .006), Y * .141, pulp);
    for (double z : {.024, h - .029})
      m.panel({x + w * .5, -.0766, z}, X * (w - .006), Z * .005, pulp);
    x += w + .002;
  }
}

inline void journal(const Maker &m, Paint cover) {
  m.box({0, 0, .013}, {.137, .207, .022}, pulp);
  for (double z : {.001, .025})
    m.box({0, 0, z}, {.145, .212, .002}, cover);
  m.box({-.071, 0, .013}, {.003, .212, .022}, cover);
  m.panel({.044, 0, .0265}, X * .009, Y * .211, walnut);
  m.panel({-.023, .052, .0265}, X * .046, Y * .013, brass);
}

inline void tea(const Maker &m) {
  m.turn({},
         {{.033, 0}, {.042, .065}, {.041, .084}, {.036, .084}, {.036, .058}},
         china);
  m.turn({0, 0, .058}, {{.036, 0}, {.037, .007}}, walnut, 12);
  constexpr Vec a{.063, 0, .058}, b{.063, 0, .029};
  m.rod({.036, 0, .062}, a, .006, china);
  m.rod(a, b, .006, china);
  m.rod(b, {.036, 0, .025}, .006, china);
}

inline void basin(const Maker &m) {
  m.turn({},
         {{.156, .001},
          {.182, .021},
          {.208, .113},
          {.207, .13},
          {.193, .13},
          {.178, .092},
          {.15, .045},
          {.072, .026}},
         china, 20);
  m.turn({}, {{.024, .026}, {.022, .031}}, steel, 10);
}

inline void tap(const Maker &m, Paint metal) {
  m.turn({}, {{.026, 0}, {.026, .012}, {.017, .018}, {.017, .228}}, metal);
  Vec prev{0, 0, .228};
  for (unsigned j = 1; j <= 8; ++j) {
    auto t = j * (tau / 16);
    Vec p{0, .095 * (std::cos(t) - 1), .228 + .095 * std::sin(t)};
    m.rod(prev, p, .012, metal);
    prev = p;
  }
  m.turn(prev, {{.017, -.027}, {.017, .004}}, metal, 8);
  m.rod({0, 0, .07}, {.064, 0, .07}, .012, metal);
  m.rod({.058, 0, .07}, {.058, -.054, .103}, .007, metal);
}

// Small copy of the same relief in each dwelling, with a shared family palette.
inline void print(const Maker &m, Id seed) {
  m.box({0, 0, 0}, {.83, .028, .65}, walnut);
  m.panel({0, -.0146, 0}, X * .791, Z * .609, pulp);
  Paint dusk{pigments[seed % 4], Finish::Paper, .85f};
  m.panel({0, -.0151, 0}, X * .692, Z * .511,
          {Color{.83, .63, .40}, Finish::Paper, .89f});
  m.at({.163, -.016, .088}, X, -Y)
      .turn({}, {{.092, 0}, {.092, .001}}, clay, 20);
  auto ridge = [&](double y, double x, double h, Paint color) {
    Vec a{-.346, y, -.255}, b{x, y, -.255}, c{.346, y, -.255};
    Vec peak{x, y, h};
    m.quad(a, b, peak, {-.346, y, -.04}, color);
    m.quad(b, c, {.346, y, -.072}, peak, color);
  };
  ridge(-.018, -.092, .142, dusk);
  dusk.color *= .49f;
  ridge(-.019, .128, .006, dusk);
  m.panel({0, -.0196, -.204}, X * .692, Z * .102, ink);
  for (unsigned j = 0; j < 4; ++j)
    m.panel({.16 - .008 * j, -.0202, -.166 - .02 * j}, X * (.11 - .014 * j),
            Z * .005, pulp);
}

inline void rug(const Maker &m, double width, double depth, Paint fabric) {
  fabric.finish = Finish::Rug;
  m.box({0, 0, .006}, {width, depth, .012}, fabric);
  Paint weave = cream;
  weave.finish = Finish::Rug;
  for (double s : {-1., 1.}) {
    m.panel({0, s * (depth * .5 - .094), .0126}, X * (width - .14), Y * .019,
            weave);
    m.panel({s * (width * .5 - .081), 0, .0126}, X * .022, Y * (depth - .21),
            weave);
    for (int i = -2; i <= 2; ++i) {
      Vec c{.22 * i, s * (depth * .5 - .166), .0127};
      m.quad(c - X * .086, c - Y * .041, c + X * .086, c + Y * .041, weave);
    }
  }
}

inline void legs(const Maker &m, double width, double depth, double h,
                 Paint material) {
  for (double x : {-.5, .5})
    for (double y : {-.5, .5}) {
      Vec p{x * width, y * depth, 0};
      m.turn(p, {{.018, 0}, {.018, .021}}, iron, 7);
      m.rod(p + Z * .013, p * .9 + Z * h, .016, material, .027);
    }
}

inline void chair(const Maker &m, Paint seat) {
  m.block({0, 0, .449}, {.49, .54, .898});
  legs(m, .436, .45, .418, walnut);
  m.soft({0, 0, .448}, {.455, .435, .073}, .063, seat);
  for (double x : {-.188, .188})
    m.rod({x, -.185, .377}, {x, -.235, .834}, .016, walnut);
  m.tilted({0, -.228, .766}, .10).soft({}, {.48, .056, .242}, .043, oak);
}
inline void sofa(const Maker &m, double width, Paint cloth, Paint accent) {
  m.block({0, -.432, .427}, {width, .864, .854});
  legs(m.at({0, -.437, 0}), width - .14, .68, .113, walnut);
  m.box({0, -.429, .122}, {width - .038, .805, .043}, walnut);
  m.soft({0, -.431, .214}, {width, .85, .16}, .071, cloth);
  m.soft({0, -.082, .506}, {width - .014, .164, .589}, .058, cloth);
  for (double sign : {-1., 1.})
    m.soft({sign * (width * .5 - .076), -.458, .43}, {.152, .808, .373}, .06,
           cloth);

  int n = width > 2.13 ? 3 : width > 1.46 ? 2 : 1;
  double span = (width - .311) / n;
  for (int i = 0; i < n; ++i) {
    double x = span * (i - .5 * (n - 1));
    m.soft({x, -.55, .366}, {span - .008, .593, .16}, .073, cloth);
    m.tilted({x, -.24, .631}, -.14)
        .soft({}, {span - .009, .185, .435}, .078, cloth);
  }
  // Toss pillows tilt away from the sitter, resting on the seat.
  for (double sign : {-1., 1.}) {
    if (sign > 0 && width < 1.6)
      continue;
    auto p = m.at({sign * (width * .5 - .38), -.438, .617},
                  glm::normalize(Vec{1, sign * .14, 0}));
    p.tilted({}, -.22).soft({}, {.374, .144, .36}, .071,
                            sign > 0 ? cream : accent);
  }
}

inline void bed(const Maker &m, double width, Paint accent) {
  m.block({0, -1.061, .43}, {width, 2.122, .86});
  legs(m.at({0, -1.059, 0}), width - .135, 1.91, .168, walnut);
  m.soft({0, -1.068, .213}, {width, 2.106, .159}, .037, oak);
  m.soft({0, -.048, .496}, {width, .094, .73}, .043, walnut);
  int panels = std::max(3, int(width / .216));
  double span = (width - .058) / panels;
  for (int j = 0; j < panels; ++j)
    m.soft({span * (j - .5 * (panels - 1)), -.104, .625},
           {span - .004, .049, .403}, .028, canvas);

  m.soft({0, -1.103, .368}, {width - .055, 1.974, .216}, .071, cream);
  m.soft({0, -1.30, .488}, {width - .024, 1.606, .125}, .087, cream);
  m.soft({0, -.611, .549}, {width - .029, .239, .054}, .035, canvas);
  m.soft({0, -1.716, .553}, {width - .011, .535, .039}, .042, accent);
  for (double y : {-1.936, -1.482})
    m.panel({0, y, .5729}, X * (width - .142), Y * .012, cream);
  unsigned pillows = width < 1.39 ? 1u : 2u;
  for (unsigned i = 0; i < pillows; ++i) {
    double x = (i - .5 * (pillows - 1)) * width * .46;
    m.tilted({x, -.332, .554}, .11)
        .soft({}, {std::min(.69, width * .88 / pillows), .39, .16}, .112,
              cream);
  }
}

// A recessed steel sink with an actual opening in the stone top.
inline void counter(const Maker &m, double span, Paint fronts, Id seed) {
  m.block({0, 0, .455}, {span, .658, .91});
  m.box({0, .019, .067}, {span - .078, .54, .134}, walnut);
  m.box({0, .012, .467}, {span - .03, .6, .678}, oak);
  for (double side : {-1., 1.})
    m.box({side * (span * .5 - .024), .012, .838}, {.018, .6, .064}, oak);
  m.box({0, .29, .838}, {span - .038, .025, .064}, oak);
  int modules = std::clamp(int(span / .61), 3, 7);
  double w = (span - .058) / modules;
  int oven = modules - 1;
  for (int i = 0; i < modules; ++i) {
    auto f = m.at({w * (i + .5 - .5 * modules), -.304, 0});
    if (i == oven) {
      f.box({0, 0, .489}, {w - .008, .028, .729}, iron);
      f.panel({0, -.015, .414}, X * (w - .097), Z * .446, ink);
      f.box({0, -.039, .694}, {w - .111, .048, .024}, steel);
      for (double sign : {-1., 1.})
        f.at({sign * .13, -.014, .788}, X, -Y)
            .turn({}, {{.035, 0}, {.033, .03}}, steel);
    } else {
      f.box({0, 0, .499}, {w - .011, .031, .726}, fronts);
      f.box({0, -.029, .779}, {.191, .03, .019}, brass);
    }
  }
  const double sink = -span * .5 + w * .5 + .07;
  auto top = [&](double l, double r, double y, double depth) {
    m.box({(l + r) * .5, y, .89}, {r - l, depth, .04}, porcelain);
  };
  top(-span * .5, sink - .24, 0, .658);
  top(sink + .24, span * .5, 0, .658);
  top(sink - .24, sink + .24, -.274, .11);
  top(sink - .24, sink + .24, .244, .17);
  // Cabinet material is recessed below the visible basin.
  m.box({sink, -.03, .814}, {.48, .378, .033}, steel);
  for (double sign : {-1., 1.}) {
    m.box({sink + sign * .238, -.03, .871}, {.005, .378, .078}, steel);
    m.box({sink, -.03 + sign * .187, .871}, {.469, .005, .078}, steel);
  }
  m.turn({sink, -.019, .8305}, {{.042, 0}, {.042, .002}}, iron);
  tap(m.at({sink, .222, .91}), steel);

  Vec hob{w * (oven + .5 - .5 * modules), 0, .91};
  m.soft(hob + Z * .009, {.608, .518, .018}, .027, ink);
  for (double x : {-.142, .142})
    for (double y : {-.116, .116})
      m.turn(hob + Vec{x, y, .018}, {{.094, 0}, {.089, .006}}, iron, 16);
  plant(m.at({-.176, .102, .91}), .416, seed);
  m.soft({.083, -.09, .925}, {.311, .306, .03}, .019, maple);
}

} // namespace omg::city::home::craft
