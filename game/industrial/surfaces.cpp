#include "engine/settlement/furnishing.hpp"
#include "game/industrial/global_models.hpp"
#include "game/runtime/home_hud_font.hpp"
#include <algorithm>
#include <cmath>
#include <format>
namespace omg::industrial {
namespace {
using enum Surface;
using Image = std::shared_ptr<TextureImage>;
Image texture(int w, int h, bool srgb, bool clamp = false) {
  return std::make_shared<TextureImage>(w, h, srgb, clamp,
                                        std::vector<uint8_t>(4 * w * h, 255));
}
struct Canvas {
  Image image;
  city::home::hud::Font font;
  int w, h;
  Canvas(int width, int height)
      : image(texture(width, height, true, true)), w(width), h(height) {}
  void pixel(int x, int y, unsigned rgb, double weight = 1) {
    auto i = 4 * ((h - y - 1) * w + x);
    for (int j = 0; j < 3; j++)
      image->rgba[i + j] =
          uint8_t(std::lerp(double(image->rgba[i + j]),
                            double((rgb >> (16 - 8 * j)) & 255), weight));
  }
  void rect(int x, int y, int dx, int dy, unsigned color) {
    for (int j = y; j < y + dy; j++)
      for (int i = x; i < x + dx; i++)
        pixel(i, j, color);
  }
  void text(std::u32string_view str, int x, int y, int width, int height,
            unsigned color) {
    int size = height;
    while (font.width(str, size) > width)
      --size;
    int left = x + (width - font.width(str, size)) / 2;
    for (auto c : str) {
      const auto &g = font.get(c, size);
      for (int j = 0; j < g.height; j++)
        for (int i = 0; i < g.width; i++) {
          int u = left + g.left + i, v = y - g.top + j;
          if (u >= 0 && u < w && v >= 0 && v < h)
            pixel(u, v, color, g.coverage[j * g.width + i] / 255.);
        }
      left += g.advance;
    }
  }
};
Material timetable(const transport::Route &route) {
  Canvas c(512, 1024);
  constexpr unsigned ink = 0x102632, ice = 0xe2e8e6;
  c.rect(0, 0, c.w, c.h, ink);

  c.rect(10, 108, 492, 906, ice);
  c.text(U"B1   |   CITY TRANSIT", 10, 57, 492, 53, ice);
  for (int i = 0; i < 17; i++) {
    c.rect(30, 180 + i * 22, 452, 3, 0xb1c4c9);
    c.rect(42 + i * 26, 172, 3, 395, 0xcbd4cf);
  }
  Point lo(route.legs[0].front().p), hi = lo;
  for (auto &leg : route.legs)
    for (auto &sample : leg) {
      lo = glm::min(lo, Point(sample.p));
      hi = glm::max(hi, Point(sample.p));
    }
  double scale = std::min(384. / (hi.x - lo.x), 260. / (hi.y - lo.y));
  auto project = [&](V p) {
    return Point{253, 344} + scale * (Point(p) - (lo + hi) * .5) * Point{1, -1};
  };
  for (int i = 0; i < 2; i++) {
    for (auto &sample : route.legs[i]) {
      auto q = project(sample.p);
      c.rect(q.x - 4, q.y - 4, 9, 9, i ? 0xd9821b : 0x008783);
    }
    auto q = project(route.legs[i].front().p);
    c.rect(q.x - 13, q.y - 13, 26, 26, ink);
    c.rect(q.x - 6, q.y - 6, 12, 12, ice);
  }
  c.text(U"RESIDENCE   /   INDUSTRIAL PARK", 34, 151, 444, 27, ink);
  c.text(U"OUTBOUND          RETURN", 36, 535, 440, 25, ink);
  c.rect(34, 551, 205, 8, 0x008783);
  c.rect(270, 551, 205, 8, 0xd9821b);
  c.rect(26, 590, 460, 53, 0x137675);
  c.text(U"FIRST DEPARTURES    /    MM:SS", 32, 616, 448, 26, ice);
  transport::Bus bus;
  int ticks = 0;
  for (int j = 0; j < 6; j++) {
    c.rect(28, 655 + j * 54, 454, 2, 0x829698);
    do {
      bus.step(route, false);
      ++ticks;
    } while (bus.motion != transport::Motion::Closing);
    auto time = std::format("{:02}:{:02}", ticks / 3600, ticks / 60 % 60);
    c.text(bus.leg ? U"PARK" : U"RESIDENCE", 36, 681 + j * 54, 230, 26, ink);
    c.text(std::u32string(time.begin(), time.end()), 286, 681 + j * 54, 163, 27,
           ink);
    bus.step(route, false);
    ++ticks;
    while (bus.motion == transport::Motion::Closing) {
      bus.step(route, false);
      ++ticks;
    }
  }
  Material m;
  m.albedoMap = c.image;
  m.albedoWeight = 1;
  m.emissive = Color(.48);
  return m;
}
Material gridDisplay(Surface s) {
  Canvas c(1024, 576);
  bool alarm = s == Trip;
  unsigned live = alarm ? 0xff6644 : 0x32e6a3;
  constexpr unsigned ice = 0xdaf4ff, yellow = 0xfad254, ink = 0x071729;
  c.rect(0, 0, 1024, 576, ink);
  c.rect(0, 0, 1024, 69, 0x153951);
  c.text(s == DispatchLoad     ? U"CC 01    /    LOAD PROFILE"
         : s == GeneratorPanel ? U"GT 01    /    TURBINE TRAIN"
         : s == Trend          ? U"CC 01    /    TURBINE TREND"
                               : U"220 kV    /    POWER DISPATCH",
         13, 47, 695, 40, ice);
  c.text(alarm                               ? U"SHEDDING"
         : (s == Trend || s == DispatchLoad) ? U"HISTORY"
                                             : U"ONLINE",
         755, 46, 241, 33, live);
  if (s == GeneratorPanel) {
    constexpr std::array names{U"INLET", U"STEAM", U"EXHAUST", U"BEARING"};
    for (int i = 0; i < 4; i++) {
      int x = 143 + 246 * i;
      for (int a = 0; a < 264; a++) {
        double t = (a + 138) * pi / 180.;
        unsigned marker = a > 211 ? 0xf06451 : a > 179 ? yellow : live;
        for (int r = 82; r < 95; r++)
          c.rect(x + int(r * cos(t)), 256 + int(r * sin(t)), 3, 3, marker);
      }
      double d = pi * (1.276 + .07 * i);
      for (int r = 0; r < 75; r++)
        c.rect(x + int(r * cos(d)), 256 + int(r * sin(d)), 6, 6, ice);
      c.text(names[i], x - 106, 397, 212, 31, ice);
      for (int j = 0; j < 10; j++)
        c.rect(x - 83 + 17 * j, 431, 12, 34, j < i + 6 ? live : 0x315572);
    }
    c.text(U"GT-01      /      THERMAL MARGINS", 10, 548, 1000, 34, ice);
  } else if (s == DispatchLoad) {
    for (int i = 0; i < 7; i++)
      c.rect(51, 106 + 61 * i, 922, 2, 0x234b61);
    for (int j = 0; j < 24; j++) {
      int x = 65 + j * 38;
      int peak = int(95 + 145 * exp(-.062 * pow(j - 8, 2)) +
                     178 * exp(-.124 * pow(j - 18, 2)));
      int solar = int(74 * exp(-.053 * pow(j - 12, 2)));
      c.rect(x, 472 - peak, 27, peak, 0x259aca);
      c.rect(x, 470 - peak - solar, 27, solar, live);
      c.rect(x, 451 - peak - solar, 28, 7, yellow);
    }
    c.text(U"00:00        06:00        12:00        18:00        24:00", 20,
           543, 984, 28, ice);
  } else if (s == Trend) {
    for (int i = 0; i < 13; i++)
      c.rect(50 + i * 77, 115, 2, 252, 0x234b61);
    for (int i = 0; i < 7; i++)
      c.rect(50, 115 + 42 * i, 926, 2, 0x234b61);
    for (int x = 0; x < 920; x++) {
      int y = int(283 - .144 * x + 23 * cos(.017 * x) + 11 * sin(.037 * x) +
                  19 * geology::fraction(x));
      c.rect(51 + x, y, 3, 6, yellow);
      c.rect(51 + x, 332 - x / 13 + int(18 * sin(x * .044)), 3, 5, live);
    }
    for (int i = 0; i < 15; i++)
      c.rect(53 + i * 62, 411, 35, 28 + int(58 * geology::fraction(i)),
             i % 4 ? live : yellow);
    c.text(U"GENERATOR    /    FEEDWATER     /    VIBRATION", 17, 552, 976, 26,
           ice);
  } else {
    c.rect(39, 185, 946, 6, yellow);
    c.rect(39, 211, 946, 4, 0x67cafa);
    constexpr std::array names{U"GT-01", U"ST-02", U"PV",
                               U"CITY",  U"RAIL",  U"M01"};
    for (int i = 0; i < 6; i++) {
      int x = 108 + 161 * i;
      unsigned wire = alarm && (i == 5 || i == 0) ? live : 0x4de4ad;
      c.text(names[i], x - 71, 128, 142, 31, ice);
      c.rect(x - 2, 146, 5, 299, wire);
      for (int y : {257, 362}) {
        c.rect(x - 22, y - 22, 44, 44, wire);
        c.rect(x - 16, y - 16, 32, 32, ink);
        c.rect(x - 5, y - 12, 10, 25, wire);
      }
      for (int j = 0; j < 160; j++) {
        double a = 2 * pi * j / 160;
        c.rect(x + int(26 * cos(a)) - 2, 445 + int(26 * sin(a)) - 2, 5, 5,
               wire);
      }
      c.text(i < 3 ? U"G" : U"T", x - 27, 456, 54, 27, ice);
    }
    c.rect(21, 501, 982, 2, 0x50778b);
    c.text(alarm ? U"ALARM    /    INDUSTRIAL FEEDER OPEN"
                 : U"NORTH BUS    /    SYNCHRONIZED",
           16, 553, 988, 33, live);
  }
  Material m;
  m.albedoMap = c.image;
  m.albedoWeight = 1;
  m.emissive = Color(1.12);
  return m;
}
Material display(Surface s) {
  bool instrument = s == Ready || s == Active || s == Alarm,
       led =
           s == Destination || s == Return || (s >= B2North && s <= HarborBus);
  bool lab = s == Report || s == Reject || s == Verified;
  Canvas c(1024, lab || instrument || s == Module || s == Panel || s == Axes
                     ? 576
                     : 128);
  constexpr unsigned ink = 0x102632, ice = 0xe2e8e6;
  c.rect(0, 0, c.w, c.h, ink);

  if (lab) {
    auto accent = s == Reject ? 0xff7357u : 0x44eacbu;
    c.rect(0, 0, 1024, 96, 0x11566a);
    c.text(U"B04   /   MATERIALS   AX17", 22, 50, 980, 52, ice);
    c.text(U"TEST SIGNAL", 22, 169, 455, 44, ice);
    c.text(U"06  CHANNELS", 22, 269, 455, 42, accent);
    c.text(U"TOL    +/-50", 22, 369, 455, 42, ice);
    for (int i = 0; i < 9; i++) {
      c.rect(512, 132 + 36 * i, 465, 3, 0x315663);
      c.rect(512 + i * 58, 132, 3, 288, 0x315663);
    }
    for (int i = 0; i < 450; i++) {
      double u = (i - 224) / 62.;
      c.rect(517 + i,
             372 -
                 int(212 * exp(-u * u) + 42 * exp(-5 * (u + 1.9) * (u + 1.9))),
             5, 9, accent);
    }
    c.rect(0, 461, 1024, 115, 0x174558);
    c.text(s == Verified ? U"REPORT   /   ACCEPTED"
           : s == Reject ? U"OFFSET   /   RECHECK"
                         : U"REFERENCE   /   1000",
           20, 520, 980, 57, accent);
  } else if (s == Axes) {
    c.rect(0, 0, 1024, 81, 0x34556a);
    c.text(U"MC 05    /    TOOL OFFSET", 17, 54, 768, 49, ice);
    c.text(U"G54", 805, 54, 185, 51, 0xffc759);
    constexpr std::array axes{U"X     + 124.500", U"Y     + 063.000",
                              U"Z     - 030.812", U"A     + 000.000",
                              U"C     + 090.000"};
    for (int i = 0; i < 5; i++) {
      c.rect(22, 97 + 73 * i, 476, 66, 0x223e4c);
      c.text(axes[i], 34, 148 + 73 * i, 448, 51, 0xa7f0da);
    }
    for (int i = 0; i < 10; i++)
      c.rect(536 + 49 * i, 104, 2, 339, 0x2a4353);
    for (int i = 0; i < 8; i++)
      c.rect(536, 104 + i * 48, 443, 2, 0x2a4353);
    c.rect(579, 160, 349, 226, 0x467d9e);
    c.rect(612, 188, 283, 170, ink);
    for (int i = 0; i < 6; i++)
      c.rect(637, 210 + 22 * i, 236, 8, 0xffca59);
    c.rect(0, 482, 1024, 94, 0x215864);
    c.text(U"T06   /   D12.00     S 3800     F 220", 12, 544, 996, 47, ice);
  } else if (s == Module || s == Panel) {
    bool assembly = s == Module;
    c.rect(0, 0, 1024, 98, 0x195565);
    c.text(assembly ? U"A03   /   FINAL ASSEMBLY" : U"PLC   /   PROCESS UNIT",
           12, 50, 794, 50, ice);
    c.text(U"01", 840, 50, 160, 51, 0x43efa2);
    for (int i = 0; i < 4; i++) {
      int y = 158 + i * 84;
      c.text(assembly ? std::u32string(U"JOINT  0") + char32_t('1' + i)
                      : std::u32string(std::array{U"DRIVE", U"SENSOR", U"GUARD",
                                                  U"INTERLOCK"}[i]),
             24, y, 276, 39, ice);
      c.rect(340, y - 19, 610, 38, 0x324e60);
      if (!assembly)
        c.rect(340, y - 19, 34, 38, 0x43efa2);
    }
    c.rect(0, 475, 1024, 101, 0x235463);
    c.text(assembly ? U"MODULE   /   FASTENER SEQUENCE"
                    : U"LOCAL   /   SERVICE",
           14, 526, 996, 41, ice);
  } else if (instrument) {
    unsigned accent = s == Active ? 0x43efa2 : s == Alarm ? 0xff583a : 0xffba39;
    c.rect(0, 0, 1024, 90, 0x195565);
    c.text(U"M01    /    ROBOT CONTROL", 12, 46, 658, 45, ice);
    c.text(s == Active  ? U"RUNNING"
           : s == Alarm ? U"CHECK"
                        : U"READY",
           693, 46, 299, 45, accent);
    for (int i = 0; i < 6; i++) {
      int y = 125 + i * 58;
      c.text(std::u32string(U"J") + char32_t('1' + i), 12, y + 12, 85, 32, ice);
      c.rect(110, y, 361, 22, 0x405362);

      c.text(U"AXIS", 475, y + 13, 91, 24, ice);
    }
    for (int i = 0; i < 9; i++) {
      c.rect(600, 160 + i * 31, 395, 2, 0x305164);
      c.rect(601 + i * 48, 147, 2, 282, 0x305164);
    }
    // The reference trace is the programmed tool height, sampled at the
    // same fixed ticks as the actuator controller.
    for (int i = 0; i < 388; i++) {
      auto robot = industry::Robot::at(i * industry::Robot::duration / 387);
      double z = industry::forward(robot.angles).tcp.z;
      c.rect(601 + i, 431 - int(z * 86), 4, 6, accent);
    }
    c.text(U"TCP   /   PROGRAM  06", 604, 120, 380, 26, ice);
    for (int i = 0; i < 4; i++) {
      c.rect(22 + 249 * i, 485, 228, 66, 0x235463);
      c.text(std::array{U"HOME", U"CYCLE", U"TOOLS", U"LOG"}[i], 25 + 249 * i,
             519, 220, 29, ice);
    }
  } else if (led) {
    c.rect(0, 0, c.w, c.h, 0x090f13);
    c.text(s == HarborBus     ? U"H6   WATERFRONT"
           : s == B2North     ? U"B2   CENTRAL M1"
           : s == B2South     ? U"B2   FOOD PARK"
           : s == B3North     ? U"B3   HSR HUB"
           : s == B3South     ? U"B3   POWER PARK"
           : s == Destination ? U"B1  INDUSTRIAL PARK"
                              : U"B1   RESIDENCE",
           24, 68, 976, 105, 0xff992f);
    for (int y = 0; y < c.h; y++)
      for (int x = 0; x < c.w; x++)
        if (x % 5 == 0 || y % 5 == 0)
          c.pixel(x, y, 0x0a0a0a, .57);
  } else if (s == Sign) {
    c.rect(0, 0, 210, 128, 0x097a78);
    c.text(U"M01", 8, 66, 190, 84, ice);
    c.text(U"AUTOMATION WORKSHOP", 226, 66, 782, 69, ice);
  } else if (s == Plate) {
    c.rect(0, 0, 1024, 128, 0xe4e7da);
    c.rect(0, 0, 121, 128, 0x165590);
    c.text(U"EV   873  61", 125, 66, 881, 121, ink);
  } else {
    c.rect(0, 0, 1024, 128, 0xffb715);
    c.text(U"CAUTION   /   HIGH VOLTAGE", 12, 65, 1000, 63, ink);
  }
  Material m;
  m.albedoMap = c.image;
  m.albedoWeight = 1;
  m.emissive =
      Color(led                                                      ? 2.4
            : (instrument || s == Module || s == Panel || s == Axes) ? .87
                                                                     : .28);
  return m;
}
Material relief(Surface s) {
  bool rock =
      s == Orchard || s == Paddy || s == Basalt || s == Ore || s == Calcite;
  bool finish = s == Brushed || s == Patina || s == Enamel;
  int n = rock || finish ? 1024 : 512;
  auto a = texture(n, n, true), b = texture(n, n, false),
       o = texture(n, n, false);
  auto profile = [&](double u, double v) {
    double d = std::abs(v - .5),
           seam = std::min(std::abs(std::remainder(u, 1.)),
                           std::abs(std::remainder(v, 1.)));
    switch (s) {
    case Calcite:
    case Basalt:
    case Ore:
    case Patina:
    case Orchard:
    case Paddy:
    case Stone:
    case Wet: {
      auto octave = [&](int freq, double x, double y) {
        x *= freq;
        y *= freq;
        auto texel = [&](int col, int row) {
          return geology::fraction(unsigned(col & (freq - 1)) +
                                   unsigned(row & (freq - 1)) * 1024) -
                 .5;
        };
        int col = int(floor(x)), row = int(floor(y));
        double t = glm::smoothstep(0., 1., x - col),
               slope = glm::smoothstep(0., 1., y - row);
        return std::lerp(
            std::lerp(texel(col, row), texel(col + 1, row), t),
            std::lerp(texel(col, row + 1), texel(col + 1, row + 1), t), slope);
      };
      double broad = octave(4, u, v), vein = octave(8, u, v + .093 * broad);
      double h = .73 * broad + .36 * vein;
      double f = .47;
      for (int k = 16; k <= 256; k *= 2) {
        h += f * octave(k, u + .023 * vein, v + .019 * broad);
        f *= .76;
      }
      if (s == Paddy)
        return .83 * h + .069 * cos(2 * pi * 38 * v + sin(2 * pi * u));
      if (s == Orchard)
        return h + .43 * octave(32, u, v) + .37 * octave(64, u, v);
      return h - .39 * exp(-557 * vein * vein);
    }
    case Pool: {
      double fold = sin(2 * pi * (2 * u + v)) +
                    .47 * sin(2 * pi * (5 * u - 3 * v)) +
                    .24 * cos(2 * pi * (11 * u + 4 * v));
      double bed = sin(2 * pi * 9 * v + fold * 2.5);
      return .16 * fold + .17 * bed - .52 * exp(-22 * bed * bed) +
             .12 * sin(2 * pi * (31 * u + 23 * v) + fold * 7);
    }
    case Brushed:
      return .014 * sin(2224 * pi * v + sin(u * 2 * pi)) +
             .009 * sin(1318 * pi * v);
    case Tyre:
      return (1. - glm::smoothstep(.31, .36, d)) *
             (glm::smoothstep(.008, .022,
                              std::abs(std::remainder(d + .08, .16))) *
                  glm::smoothstep(
                      .03, .17, std::abs(std::remainder(u * 48 + 3 * d, 1.))) -
              1.);
    case Weathered:
      return -.43 * std::exp(-6 * v);
    case Rib:
      return glm::smoothstep(.21, .37, std::abs(std::remainder(u * 8, 1.))) -
             1.;
    case Vinyl:
      return .24 * std::sin(2 * pi * u * 28);
    case Tile:
    case Epoxy:
      return glm::smoothstep(0., s == Tile ? .012 : .004, seam) - 1.;
    default:
      return 0.;
    }
  };
  // Periodic fields are shared by albedo, roughness and finite differences.
  std::vector<float> reliefField;
  if (rock || finish) {
    reliefField.resize(n * n);
    for (int y = 0; y < n; y++)
      for (int x = 0; x < n; x++) {
        double u = double(x) / n, v = double(y) / n;
        double h = profile(u, v);
        if (s == Calcite)
          h = 1.18 * h + .134 * sin(28 * pi * v + sin(6 * pi * u) + 3.7 * h) +
              .045 * sin(212 * pi * u + 3 * h);
        if (s == Basalt || s == Ore) {
          double seam = sin(2 * pi * (u * 3 + v) + h * 1.37 + sin(6.28 * v));
          h -= .28 * exp(-184 * seam * seam);
        }
        reliefField[y * n + x] = float(h);
      }
  }
  auto heightAt = [&](int x, int y) {
    if (rock || finish)
      return double(reliefField[(y & (n - 1)) * n + (x & (n - 1))]);
    return profile(double(x) / n, double(y) / n);
  };
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++) {
      unsigned i = y * n + x, k = i * 4;
      double u = double(x) / n, v = double(y) / n, h = heightAt(x, y);
      double grain =
          double((i * 2654435761u ^ (i * i * 47539u)) >> 24) / 255. - .5;
      double wave = .45 * std::sin(2 * pi * (u + v)) +
                    .3 * std::sin(2 * pi * (3 * u - 7 * v)) +
                    .25 * std::sin(2 * pi * 13 * v + std::sin(14 * pi * u));
      double strength = s == Asphalt ? 94
                        : s == Steel ? 7
                        : s == Tyre  ? 12
                                     : 29;
      double value = (s == Tyre      ? 39.
                      : s == Asphalt ? 123.
                                     : 220.) +
                     (s == Tyre ? 14 : 55) * h +
                     strength * (grain + .48 * wave);
      if (s == Orchard || s == Paddy) {
        value = 177 + 142 * h + grain * 74 + wave * 19;
      }
      if (s == Stone || s == Wet)
        value = 176 + 95 * h + grain * 69 + wave * 35;
      if (s == Steel)
        value += 11 * std::sin(y * 16.);
      if (s == Wood)
        value += 16 * std::sin(300 * v + 5 * wave);
      if (s == Concrete)
        value -= 34 * std::exp(-9 * v);
      if (s == Fabric)
        value += 16 * ((x + y) % 2);
      auto byte = [](double channel) {
        return uint8_t(std::clamp(channel, 0., 255.));
      };
      V norm = glm::normalize(
          V{heightAt(x - 1, y) - heightAt(x + 1, y) + grain * .12,
            (s == Tyre ? 4. : 1.) * (heightAt(x, y - 1) - heightAt(x, y + 1)) +
                grain * .09,
            s == Stone || s == Wet ? .58
            : s == Pool            ? 2.8
            : s == Rib             ? .69
            : s == Steel           ? 3.
                                   : 1.});
      Color tone(1);
      double polish = 0;
      if (s == Ore || s == Basalt || s == Patina) {
        double rust = glm::smoothstep(.19, .48, h + .16 * wave + .24 * grain);
        rust *= s == Basalt ? .36 : s == Patina ? .52 : .82;
        tone = glm::mix(Color(.75, .805, .891), Color(1.42, .64, .29),
                        float(rust));
        value = 172 + 95 * h + grain * 78 + wave * 31;
        polish = s == Basalt ? 0. : 1. - rust;
        norm = normalize(norm + V(grain * .19, grain * .25, 0));
      }
      if (s == Calcite)
        value = 211 + 94 * h + grain * 62 + wave * 31;
      if (s == Enamel)
        value = 242 + grain * 17 + wave * 10;
      if (s == Brushed) {
        value = 249 + grain * 11 + wave * 6 + sin(851 * v) * 4;
        norm = normalize(V(norm.x * .085, norm.y * .4, 1));
        polish = 1;
      }
      for (int j = 0; j < 3; j++) {
        a->rgba[k + j] = byte(value * tone[j] + j);
        b->rgba[k + j] = byte((1 + norm[j]) * 127.5);
      }
      o->rgba[k] = byte(247 + 54 * h);
      o->rgba[k + 1] =
          byte((rock || finish ? 204. + 35 * h - 49 * polish : 218.) +
               grain * 48 + wave * 13);
      o->rgba[k + 2] =
          s == Steel || s == Rib || s == Weathered ? 255 : byte(polish * 255);
    }
  Material m;
  m.albedoMap = a;
  m.normalMap = b;
  m.ormMap = o;
  m.normalScale = m.albedoWeight = 1;
  m.metallic = s == Steel ? .56 : s == Rib || s == Weathered ? .32 : 0;
  m.roughness = s == Wet     ? .31
                : s == Pool  ? .135
                : s == Steel ? .46
                : s == Epoxy ? .39
                : s == Rib   ? .49
                             : .86;
  if (rock || finish) {
    m.metallic = s == Brushed ? 1 : s == Ore ? .56 : s == Patina ? .71 : 0;
    m.roughness = s == Brushed   ? .436
                  : s == Calcite ? .395
                  : s == Enamel  ? .466
                  : s == Patina  ? .81
                                 : .872;
  }
  return m;
}
Material transitPanel(Surface s) {
  bool strip = s == RouteStrip, kiosk = s == Kiosk;
  Canvas c(1024, strip ? 128 : 1024);
  constexpr unsigned white = 0xeaf4ed, ink = 0x122837, sea = 0x087c7b;
  c.rect(0, 0, 1024, c.h, kiosk ? ink : white);
  if (s == HarborMap) {
    c.rect(0, 0, 1024, 228, sea);
    c.text(U"H6  WATERFRONT", 20, 102, 980, 109, white);
    c.rect(141, 321, 47, 472, sea);
    for (int i = 0; i < 2; i++) {
      c.rect(100, 311 + 426 * i, 128, 128, ink);
      c.rect(122, 333 + 426 * i, 84, 84, white);
      c.text(i ? U"WATERFRONT" : U"HARBOR HSR", 259, 364 + 426 * i, 716, 102,
             ink);
    }
    c.text(U"G101 / K201", 266, 521, 621, 58, sea);
  } else if (strip) {
    c.rect(0, 0, 163, 128, sea);
    c.text(U"M1", 10, 64, 144, 92, white);
    c.rect(253, 54, 660, 10, sea);
    for (int i = 0; i < 3; i++) {
      int x = 253 + i * 330;
      c.rect(x - 17, 42, 34, 34, sea);
      c.rect(x - 9, 50, 18, 18, white);
      c.text(std::array{U"WORKS", U"CENTRAL", U"HSR HUB"}[i], x - 104, 101, 208,
             29, ink);
    }
  } else {
    c.rect(0, 0, 1024, 148, sea);
    c.text(kiosk ? U"M1    TICKETS" : U"M1    TRANSFER MAP", 34, 69, 933, 84,
           white);
    if (kiosk) {
      for (int k = 0; k < 3; k++) {
        c.rect(48, 210 + k * 199, 923, 163, 0x265774);
        c.text(
            std::array{U"01    WORKS", U"02    CENTRAL", U"03    HSR HUB"}[k],
            92, 294 + k * 199, 819, 72, white);
      }
      c.rect(48, 836, 923, 129, 0xf1ac33);
      c.text(U"TAP CARD    3.00", 60, 903, 900, 69, ink);
    } else {
      for (int k = 0; k < 8; k++) {
        c.rect(52, 210 + 92 * k, 920, 4, 0xc5d4d6);
        c.rect(90 + 118 * k, 181, 4, 757, 0xc5d4d6);
      }
      for (int x = 0; x < 780; x++) {
        c.rect(106 + x, 342 + int(123 * sin(x * .009)), 12, 13, 0xd88823);
        c.rect(106 + x, 557, 12, 17, sea);
        c.rect(106 + x, 752 - int(256 * exp(-pow((x - 466.) / 187., 2))), 13,
               12, 0xad3856);
      }
      for (int j = 0; j < 3; j++) {
        c.rect(101 + j * 381, 536, 58, 58, ink);
        c.rect(109 + j * 381, 544, 42, 42, white);
        c.text(std::array{U"WORKS", U"CENTRAL", U"HSR HUB"}[j], 17 + j * 379,
               642, 235, 48, ink);
      }
      c.text(U"B1    B2    B3     /    M1", 31, 954, 964, 44, ink);
    }
  }
  Material m;
  m.albedoMap = c.image;
  m.albedoWeight = 1;
  m.emissive = Color(strip ? 1.1 : .62);
  return m;
}
Material material(Surface s) {
  Material m;
  switch (s) {
  case Wire:
  case ScreenGlass:
  case SolarGlass:
  case Glass:
    m.model = Material::Model::Glass;
    break;
  case Coat:
    m.metallic = .44;
    m.roughness = .24;
    break;
  case RailGlass:
  case Tint:
    m.metallic = .17;
    m.roughness = .15;
    break;
  case Matte:
    m.roughness = .52;
    break;
  case Headliner:
    m.roughness = .831;
    break;
  case TunnelLamp:
    m.emissive = {.472, .571, .628};
    break;
  case White:
    m.emissive = {3.3, 3.1, 2.85};
    break;
  case Amber:
    m.emissive = {2, .39, .008};
    break;
  case Green:
    m.emissive = {.025, 2.7, .31};
    break;
  case Red:
    m.emissive = {3, .015, .006};
    break;
  case HarborMap:
  case RailMap:
  case Kiosk:
  case RouteStrip:
    return transitPanel(s);
  case B2North:
  case B2South:
  case B3North:
  case HarborBus:
  case B3South:
  case Destination:
  case Return:
  case Sign:
  case Ready:
  case Active:
  case Alarm:
  case Module:
  case Axes:
  case Panel:
  case Report:
  case Reject:
  case Verified:
  case Warning:
  case Plate:
    return display(s);
  case Grid:
  case Trip:
  case Trend:
  case DispatchLoad:
  case GeneratorPanel:
    return gridDisplay(s);
  default:
    return relief(s);
  }
  return m;
}
} // namespace
Model flightScreens(const transport::FlightPose &m, unsigned checks) {
  Canvas c(1920, 396);
  constexpr unsigned white = 0xf6f7eb, green = 0x62eb94, cyan = 0x40d6f9,
                     amberMark = 0xe7ac3c;
  c.rect(0, 0, 1920, 396, 0x081117);
  auto number = [](int v) {
    auto s = std::to_string(v);
    return std::u32string(s.begin(), s.end());
  };
  auto ring = [&](int x, int y, int radius, unsigned color) {
    for (int i = 0; i < 460; i++) {
      double a = i * pi / 230;
      c.rect(x + int(radius * cos(a)), y + int(radius * sin(a)), 3, 3, color);
    }
  };
  for (int i = 0; i < 5; ++i) {
    int x = i * 384;
    c.rect(x + 11, 13, 361, 372, 0x121e28);
    if (i == 0 || i == 4) {
      c.rect(x + 49, 61, 288, 123, 0x226dcc);
      c.rect(x + 49, 184, 288, 144, 0x985428);
      for (int d = -5; d <= 5; d++)
        c.rect(x + 152, 182 + d * 18, 81, 3, white);
      c.rect(x + 47, 181, 287, 4, white);
      c.rect(x + 25, 165, 72, 49, 0x0a171d);
      c.rect(x + 276, 165, 93, 49, 0x0a171d);
      c.text(number(int(m.speed * 1.944)), x + 26, 193, 68, 28, green);
      c.text(number(int(m.altitude * 3.281)), x + 278, 193, 86, 29, green);
      c.text(U"SPEED   LOC   G/S", x + 11, 39, 354, 22, green);
      c.text(U"QNH 1013", x + 29, 359, 316, 23, cyan);
      for (int k = -1; k <= 1; k++)
        c.rect(x + 171 + 69 * k, 194, 41, 8, amberMark);
    } else if (i == 2) {
      c.text(U"AUTO FLIGHT", x + 20, 42, 340, 28, cyan);
      for (int a = 0; a < 2; a++)
        for (int j = 0; j < 2; j++) {
          int xx = x + 114 + j * 153, yy = 123 + a * 132;
          ring(xx, yy, 57, white);
          c.rect(xx - 2, yy - 47, 5, 38, green);
          c.text(a ? U"641" : U"86.7", xx - 43, yy + 22, 91, 24, green);
        }
      c.text(m.gear == 1 ? U"GEAR DOWN" : U"GEAR UP", x + 7, 341, 370, 23,
             green);
      for (int a = 0; a < 4; a++)
        c.rect(x + 49 + a * 78, 365, 57, 6,
               checks & (1 << a) ? green : amberMark);
    } else {
      for (int r = 1; r <= 3; r++)
        ring(x + 191, 199, 48 * r, 0x7dabbf);
      c.rect(x + 189, 49, 5, 286, 0xd33bf7);
      for (int j = 0; j < 7; j++)
        c.rect(x + 113 + j * 22, 201, 9, 3, white);
      c.rect(x + 164, 224, 57, 6, green);
      c.rect(x + 189, 215, 5, 43, green);
      c.text(m.body.axes[0].x > 0 ? U"ILS   RWY 09" : U"ILS   RWY 27", x + 23,
             34, 337, 22, green);
      c.text(U"ARC  20 NM", x + 22, 362, 337, 20, cyan);
    }
  }
  Tooling b;
  b.panel(sheet(Sign), {15.891, 0, .813}, -2.323 * Y, .426 * Z);
  auto &mesh = b.layers.at(Sign);
  mesh.finalize();
  Material mat;
  mat.albedoMap = c.image;
  mat.albedoWeight = 1;
  mat.emissive = Color(1.3);
  Model result{{std::make_shared<Mesh>(std::move(mesh)), mat}};
  for (int j = 0; j < 5; ++j) {
    int x = 0;
    Canvas control(360, 147);
    control.rect(x, 0, 360, 147, 0x09131a);
    control.text(
        std::array{U"SPEED", U"HEADING", U"MODE", U"ALT FT", U"BARO"}[j], x, 36,
        360, 38, 0xced8de);
    control.text(std::array{number(int(m.speed * 1.944)),
                            m.body.axes[0].x > 0 ? std::u32string(U"090")
                                                 : std::u32string(U"270"),
                            std::u32string(m.gear == 1 ? U"LAND" : U"NAV"),
                            number(int(m.altitude * 3.281)),
                            std::u32string(U"1013")}[j],
                 x, 106, 360, 71, 0xffb047);
    Tooling pilot;
    pilot.panel(sheet(Sign), {15.705, (2 - j) * .498, 1.129}, -.207 * Y,
                .094 * Z);
    auto &displayMesh = pilot.layers.at(Sign);
    displayMesh.finalize();
    mat.albedoMap = control.image;
    result.push_back({std::make_shared<Mesh>(std::move(displayMesh)), mat});
  }
  return result;
}
Model deskScreens(unsigned speed, unsigned limit, transport::Aspect aspect) {
  Model result;
  Canvas c(1536, 304);
  constexpr unsigned white = 0xf4f6e8, sky = 0x69ccf7, green = 0x62e89b,
                     caution = 0xffb332;
  auto number = [](unsigned x) {
    auto s = std::to_string(x);
    return std::u32string(s.begin(), s.end());
  };
  c.rect(0, 0, 1536, 304, 0x09111f);
  for (int i = 0; i < 4; i++) {
    int x = i * 384;
    c.rect(x + 6, 6, 372, 292, 0x172131);
    c.rect(x + 10, 12, 364, 28, 0x233954);
    c.text(std::array{U"G101   /   BLOCK", U"ATP   /   KM/H",
                      U"CTCS   /   LIMIT", U"TRACTION   /   BRAKE"}[i],
           x + 22, 26, 340, 21, white);
    c.rect(x + 13, 270, 358, 3, 0x3f6079);
  }
  for (int i = 0; i < 6; i++) {
    int x = 32 + i * 54;
    c.rect(x, 123, 43, 8, i < 4 ? green : white);
    c.rect(x, 182, 43, 5, sky);
    c.text(number(i + 1), x, 152, 42, 16, white);
  }
  c.text(U"ROUTE   LOCKED", 26, 228, 328, 22, white);
  auto arc = [&](int x, int y, int radius, unsigned level) {
    for (int k = 0; k <= 360; ++k) {
      double a = (k / 360. * 1.18 - .09) * pi;
      int xx = x - int(cos(a) * radius), yy = y - int(sin(a) * radius);
      c.rect(xx - 4, yy - 4, 9, 9,
             unsigned(k) > level ? 0x556273
             : level > limit     ? caution
                                 : green);
      if (k % 30 == 0)
        c.rect(x - int(cos(a) * (radius + 13)) - 2,
               y - int(sin(a) * (radius + 13)) - 2, 5, 5, white);
    }
  };
  arc(576, 203, 126, speed);
  c.text(number(speed), 460, 197, 232, 74, white);
  c.text(U"KM/H", 495, 247, 162, 19, sky);
  unsigned signal = aspect == transport::Aspect::Stop       ? 0xef3624
                    : aspect == transport::Aspect::Approach ? caution
                                                            : green;
  for (int i = -34; i <= 34; ++i)
    for (int j = -34; j <= 34; ++j)
      if (i * i + j * j < 1130)
        c.pixel(858 + i, 142 + j, signal);
  c.text(number(limit), 907, 143, 221, 65, white);
  c.text(signal == green     ? U"PROCEED"
         : signal == caution ? U"APPROACH"
                             : U"STOP",
         804, 232, 306, 30, signal);
  for (int i = 0; i < 2; i++) {
    int x = 1251 + 185 * i;
    arc(x, 172, 68, i ? 32 : 243);
    c.text(i ? U"0.1" : U"0.55", x - 64, 167, 128, 32, white);
    c.text(i ? U"BC MPa" : U"MR MPa", x - 68, 234, 136, 19, sky);
  }
  Tooling t;
  t.panel(sheet(Sign), {4.107, 0, 1.241}, -1.744 * Y, .339 * Z);
  auto &mesh = t.layers.at(Sign);
  mesh.finalize();
  Material mat;
  mat.albedoMap = c.image;
  mat.albedoWeight = 1;
  mat.emissive = Color(1.28);
  result.push_back({std::make_shared<Mesh>(std::move(mesh)), mat});
  return result;
}
Piece placard(std::u32string_view title, V center, V span, double height) {
  Canvas c(1024, 128);
  c.rect(0, 0, 1024, 128, 0x132d39);
  c.rect(0, 0, 163, 128, 0x0e7a76);
  auto train = title.starts_with(U"G101 ") || title.starts_with(U"K201 ");
  c.text(title.substr(0, train ? 4 : 3), 6, train ? 83 : 66, 151, 82, 0xffffff);
  c.text(title.substr(train ? 5 : 4), 185, train ? 81 : 66, 817, 76, 0xf3f1df);
  Tooling b;
  b.panel(sheet(Surface::Sign), center, span, height * Z);
  auto &m = b.layers.at(Surface::Sign);
  m.finalize();
  Material mat;
  mat.albedoMap = c.image;
  mat.albedoWeight = 1;
  mat.emissive = Color(.38);
  return {std::make_shared<Mesh>(std::move(m)), mat};
}
Piece Tooling::routePanel(const transport::Route &route) {
  auto node = layers.extract(Map);
  auto &m = node.mapped();
  m.finalize();
  return {std::make_shared<Mesh>(std::move(m)), timetable(route)};
}
Model Tooling::finish() {
  static std::map<Surface, Material> library;
  Model result;
  for (auto &[kind, m] : layers) {
    m.finalize();
    if (!library.contains(kind))
      library.emplace(kind, material(kind));
    result.push_back({std::make_shared<Mesh>(std::move(m)), library.at(kind)});
  }
  layers.clear();
  return result;
}
void Tooling::patch(Finish f, unsigned nu, unsigned nv, V out,
                    const std::function<V(double, double)> &fn,
                    glm::vec2 scale) {
  auto &m = layers[f.kind];
  auto base = unsigned(m.vertices.size());
  auto idx = [=](unsigned i, unsigned j) { return base + j * (nu + 1) + i; };
  auto pos = [&](unsigned i, unsigned j) {
    return m.vertices[idx(i, j)].position;
  };
  for (unsigned j = 0; j <= nv; j++)
    for (unsigned i = 0; i <= nu; i++) {
      double u = double(i) / nu, v = double(j) / nv;
      auto &p = m.vertices.emplace_back();
      p.position = fn(u, v);
      p.uv = glm::vec2(u, v) * scale;
      p.albedo = f.c;
      p.metalRough = f.kind == Wire          ? glm::vec2(-26, .5)
                     : f.kind == ScreenGlass ? glm::vec2(-28, .17)
                     : f.kind == SolarGlass  ? glm::vec2(-27, .15)
                     : f.kind == Glass
                         ? city::home::finish(city::home::Finish::Glass, .17)
                         : glm::vec2(0, f.kind == Brushed       ? 24
                                        : f.kind == Coat        ? 9
                                        : f.kind == RailGlass   ? 25
                                        : f.kind == Tint        ? 10
                                        : f.kind >= Destination ? 22
                                                                : .5);
    }
  unsigned a = nu / 2, b = nv / 2;
  float sign = glm::dot(V(glm::cross(pos(a + 1, b) - pos(a, b),
                                     pos(a, b + 1) - pos(a, b))),
                        out) < 0
                   ? -1
                   : 1;
  for (unsigned j = 0; j <= nv; j++)
    for (unsigned i = 0; i <= nu; i++) {
      auto du = pos(std::min(nu, i + 1), j) - pos(i ? i - 1 : i, j),
           dv = pos(i, std::min(nv, j + 1)) - pos(i, j ? j - 1 : j);
      auto d = idx(i, j);
      auto &p = m.vertices[d];
      p.normal = sign * glm::normalize(glm::cross(du, dv));
      p.tangent = {glm::normalize(du), sign};
      if (i && j) {
        auto c = d - 1, r = d - nu - 1, q = r - 1;
        if (sign > 0)
          m.indices.insert(m.indices.end(), {q, r, d, q, d, c});
        else
          m.indices.insert(m.indices.end(), {q, d, r, q, c, d});
      }
    }
}
void Tooling::panel(Finish f, V p, V u, V v) {
  patch(f, 1, 1, glm::cross(u, v),
        [&](double a, double b) { return p + (a - .5) * u + (b - .5) * v; });
}
void Tooling::box(Finish f, V p, V size, double bevel, glm::dmat3 axes) {
  V half = size * .5, core = half - bevel;
  for (int i = 0; i < 3; i++)
    for (double sign : {-1., 1.}) {
      int a = (i + 1) % 3, b = (i + 2) % 3;
      // Keep the texture grain vertical on the long facade and door faces.
      if (i == 1)
        std::swap(a, b);
      int n = bevel ? 5 : 1;
      auto coord = [&](double u, int k) {
        if (!bevel)
          return (2 * u - 1) * half[k];
        return (u < .5 ? -1. : 1.) *
               (core[k] + bevel * (std::abs(u - .5) * 2.5 - .25));
      };
      patch(
          f, n, n, axes[i] * sign,
          [&](double u, double v) {
            V q{};
            q[i] = sign * half[i];
            q[a] = coord(u, a);
            q[b] = coord(v, b);
            if (bevel) {
              auto inner = glm::clamp(q, -core, core);
              q = inner + bevel * glm::normalize(q - inner);
            }
            return p + axes * q;
          },
          glm::vec2(size[a], size[b]) / (f.kind == Epoxy ? 2.65f : 1.f));
    }
}
void Tooling::tube(Finish f, V a, V b, double r, int sides) {
  V n = glm::normalize(b - a),
    x = glm::normalize(glm::cross(n, std::abs(n.z) > .9 ? Y : Z)),
    y = glm::cross(n, x);
  auto ray = [&](double t) {
    return r * (std::cos(2 * pi * t) * x + std::sin(2 * pi * t) * y);
  };
  patch(f, sides, 1, -x,
        [&](double u, double v) { return glm::mix(a, b, v) + ray(u); });
  for (double s : {-1., 1.})
    patch(f, sides, 1, s * n, [&](double u, double v) {
      return (s < 0 ? a : b) + (.02 + .98 * v) * ray(u);
    });
}
void Tooling::beam(Finish f, V a, V b, double w, double d) {
  auto n = glm::normalize(b - a),
       u = glm::normalize(glm::cross(n, std::abs(n.z) > .9 ? Y : Z));
  box(f, (a + b) * .5, {w, d, glm::distance(a, b)}, 0,
      {u, glm::cross(n, u), n});
}
void Tooling::bend(Finish f, V a, V b, V c, double r) {
  auto dir = glm::normalize(glm::cross(b - a, c - b));
  patch(f, 16, 10, -dir, [&](double u, double v) {
    V t = glm::normalize(glm::mix(b - a, c - b, u));
    return glm::mix(glm::mix(a, b, u), glm::mix(b, c, u), u) +
           r * (std::cos(2 * pi * v) * dir +
                std::sin(2 * pi * v) * glm::cross(t, dir));
  });
}
} // namespace omg::industrial
