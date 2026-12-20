#pragma once

#include "engine/settlement/furnishing_plan.hpp"
#include <tuple>

namespace omg::city::home::rooms {
template <class Emit> void tabletop(const Maker &m, double height, Emit emit) {
  auto first = m.start();
  emit(m.at(Z * height));
  m.fit.details.push_back({first, m.start(), m.position(Z * height).z});
}

constexpr Paint hazard{{.98, .49, .022}, Finish::Lacquer, .53f};
constexpr Paint oxide{{.71, .137, .024}, Finish::Lacquer, .44f};
constexpr Paint enamel{{.029, .128, .208}, Finish::Lacquer, .42f};
constexpr Paint brushed{{.49, .52, .55}, Finish::Brushed, .43f};

inline void tote(const Maker &m, Paint body) {
  m.box({0, 0, .149}, {.531, .49, .298}, body);
  m.box({0, 0, .311}, {.562, .52, .026}, body);
  m.box({0, -.248, .24}, {.137, .007, .035}, iron);
  for (int j = -1; j <= 1; ++j)
    m.box({.19 * j, -.251, .105}, {.018, .012, .19}, body);
  m.panel({.104, -.246, .119}, .117 * X, .084 * Z, pulp);
}

inline void rack(const Maker &m, Id seed) {
  for (double x : {-1.065, 1.065}) {
    for (double y : {-.38, .38}) {
      m.box({x, y, .014}, {.115, .112, .028}, iron);
      m.box({x, y, 1.26}, {.076, .075, 2.464}, enamel);
      m.box({x, y, .158}, {.085, .084, .25}, hazard);
    }
    for (int i = 0; i < 3; ++i) {
      double y = i % 2 ? .35 : -.35;
      m.rod({x, y, .31 + .71 * i}, {x, -y, 1.02 + .71 * i}, .018, brushed);
    }
  }
  for (int tier = 0; tier < 4; ++tier) {
    double z = .18 + .62 * tier;
    for (double y : {-.38, .38})
      m.box({0, y, z - .084}, {2.054, .073, .1}, oxide);
    m.box({0, 0, z - .017}, {2.054, .84, .034}, brushed);
    for (int j = -1; j <= 1; ++j) {
      auto key = derive(seed, 1361, tier * 3 + j + 1);
      double x = .654 * j;
      m.panel({x, -.417, z - .082}, .184 * X, .052 * Z, pulp);
      if ((key & 7) == 0)
        continue;
      tabletop(m, z, [&](auto t) {
        auto cargo = t.at({x, -.051, 0});
        if (key & 1) {
          tote(cargo, key & 2 ? enamel : oxide);
        } else {
          double h = .29 + .046 * ((key >> 2) % 4);
          cargo.box({0, 0, h * .5}, {.56, .55, h}, key & 16 ? oak : maple);
          for (double side : {-.21, .21}) {
            cargo.panel({side, -.2756, h * .5}, .026 * X, h * Z, iron);
            cargo.panel({side, 0, h + .0006}, .026 * X, .55 * Y, iron);
          }
          cargo.panel({0, -.2755, .175}, .175 * X, .107 * Z, pulp);
        }
      });
    }
  }
}

inline void pallet(const Maker &m, Id seed) {
  for (double x : {-.525, 0., .525})
    m.box({x, 0, .054}, {.13, .792, .108}, oak);
  for (int i = -2; i <= 2; ++i)
    m.box({0, .16 * i, .124}, {1.2, .148, .032}, maple);
  tabletop(m, .14, [&](auto deck) {
    for (double x : {-.296, .296}) {
      auto barrel = deck.at({x, 0, 0});
      Paint body = (seed & 1) ? enamel : oxide;
      barrel.turn({},
                  {{.252, 0},
                   {.267, .012},
                   {.267, .034},
                   {.256, .04},
                   {.256, .815},
                   {.268, .82},
                   {.268, .84},
                   {.252, .84}},
                  body, 16);
      for (double z : {.247, .583})
        barrel.turn({0, 0, z},
                    {{.256, 0}, {.268, .009}, {.268, .038}, {.256, .046}},
                    brushed, 16, false);
      barrel.turn({.13, 0, .84}, {{.041, 0}, {.041, .019}}, iron, 10);
      barrel.panel({0, -.257, .434}, .148 * X, .108 * Z, pulp);
      barrel.panel({0, -.258, .469}, .134 * X, .026 * Z, hazard);
    }
  });
}

inline void toolChest(const Maker &m) {
  for (double x : {-.36, .36})
    for (double y : {-.25, .25})
      m.box({x, y, .041}, {.092, .082, .082}, iron);
  m.box({0, .018, .474}, {.902, .616, .784}, oxide);
  for (int i = 0; i < 6; ++i) {
    double z = .167 + i * .121;
    m.box({0, -.30, z}, {.863, .02, .112}, oxide);
    m.box({0, -.322, z + .028}, {.759, .024, .022}, brushed);
  }
  m.box({0, 0, .893}, {.932, .678, .054}, oak);
}

inline void press(const Maker &m, Id seed) {
  for (double x : {-.71, .71}) {
    m.box({x, 0, .036}, {.44, .718, .072}, iron);
    m.box({x, 0, .456}, {.4, .683, .768}, enamel);
    for (int i = 0; i < 6; ++i)
      m.panel({x, -.342, .53 + i * .037}, .29 * X, .017 * Z, iron);
  }
  m.box({0, 0, .844}, {1.904, .827, .088}, brushed);
  m.box({0, .263, .392}, {1.02, .068, .216}, enamel);
  tabletop(m, .888, [&](auto t) {
    auto drill = t.at({-.356, 0, 0});
    drill.box({0, 0, .047}, {.574, .653, .094}, iron);
    drill.turn({0, .216, .094}, {{.072, 0}, {.072, .75}}, steel);
    drill.box({0, .041, .808}, {.323, .632, .211}, enamel);
    drill.box({0, -.276, .804}, {.282, .009, .077}, hazard);
    drill.turn({0, -.147, .494},
               {{.015, 0}, {.015, .132}, {.064, .156}, {.064, .209}}, steel);
    drill.box({0, -.09, .139}, {.382, .296, .09}, brushed);
    for (double x : {-.144, .144})
      drill.box({x, -.09, .222}, {.051, .257, .076}, iron);
    drill.rod({.162, .046, .78}, {.336, -.177, .61}, .017, iron);
    drill.rod({.336, -.177, .61}, {.389, -.245, .558}, .029, oxide);
    tote(t.at({.508, .048, 0}), seed & 1 ? oxide : enamel);
  });
}

inline void serviceCounter(const Maker &m, Paint timber) {
  m.box({0, 0, .059}, {2.19, .61, .118}, iron);
  m.box({0, 0, .582}, {2.32, .68, .928}, timber);
  m.panel({0, -.341, .66}, 2.31 * X, .253 * Z, enamel);
  for (int i = -1; i <= 1; ++i)
    m.panel({.15 * i, -.342, .66}, .074 * X, .105 * Z, brass);
  m.soft({0, 0, 1.076}, {2.431, .781, .06}, .043, porcelain);
  tabletop(m, 1.106, [](auto t) {
    t.box({0, 0, .013}, {.373, .24, .026}, iron);
    t.box({0, 0, .078}, {.079, .042, .104}, steel);
    t.soft({0, 0, .217}, {.451, .055, .174}, .014, iron);
    journal(t.at({.62, -.082, 0}), teal);
    for (int j = 0; j < 3; ++j) {
      auto tray = t.at({-.693, 0, j * .055});
      tray.box({0, 0, .007}, {.282, .33, .014}, brushed);
      for (double x : {-.134, .134})
        tray.box({x, 0, .0345}, {.014, .33, .041}, iron);
      tray.box({0, 0, .022}, {.21, .29, .016}, pulp);
    }
  });
}

inline void waiting(const Maker &m, double width, Paint cover) {
  for (double x : {-.32 * width, .32 * width}) {
    m.box({x, 0, .016}, {.092, .484, .032}, brushed);
    m.box({x, 0, .185}, {.06, .071, .306}, iron);
  }
  m.box({0, 0, .363}, {width - .086, .164, .05}, brushed);
  int n = int(std::round(width / .6));
  for (int j = 0; j < n; ++j) {
    auto seat = m.at({(j - (n - 1) * .5) * .6, 0, 0});
    seat.box({0, .183, .548}, {.092, .036, .32}, iron);
    seat.soft({0, 0, .427}, {.542, .49, .078}, .063, cover);
    seat.soft({0, .22, .677}, {.542, .089, .35}, .035, cover);
  }
}

inline void bulletin(const Maker &m, Id seed) {
  m.box({0, .003, 0}, {1.518, .044, .817}, walnut);
  m.panel({0, -.020, 0}, X * 1.45, Z * .756, enamel);
  for (int i = -2; i <= 2; ++i) {
    double x = .276 * i, z = .063 * ((derive(seed, 1212, i + 2) % 3) - 1.);
    m.panel({x, -.021, z}, .241 * X, .433 * Z, pulp);
    m.panel({x, -.022, z + .164}, .192 * X, .043 * Z, oxide);
    for (int j = 0; j < 7; ++j)
      m.panel({x, -.022, z + .092 - .037 * j}, .184 * X, .009 * Z, ink);
  }
}

inline void studyTable(const Maker &m, Paint timber, Paint book) {
  for (double x : {-.89, .89})
    m.box({x, 0, .364}, {.096, .86, .728}, timber);
  m.box({0, 0, .753}, {2.319, 1.048, .05}, timber);
  tabletop(m, .778, [&](auto t) {
    for (double x : {-.62, .62}) {
      for (double y : {-.314, .314})
        journal(t.at({x, y, 0}), book);
      t.turn({x, 0, 0}, {{.089, 0}, {.089, .021}, {.013, .041}, {.013, .335}},
             brass);
      t.soft({x, 0, .374}, {.489, .173, .078}, .036, enamel);
    }
  });
}
} // namespace omg::city::home::rooms
