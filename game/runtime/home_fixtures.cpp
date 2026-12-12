#include "engine/settlement/furnishing_items.hpp"
#include "game/runtime/home_mesh.hpp"
#include <cmath>
#include <initializer_list>
#include <utility>

namespace omg::city::home::craft {
namespace {
// Enamel strokes in an 80-unit cell. Each pair of vertices shares a
// mitre with the next stroke, so the outline has no gaps at an angle.
void numeral(const Maker &m, unsigned d, double pitch) {
  const double unit = pitch / 80.;
  auto path = [&](std::initializer_list<Point> points, bool closed = false) {
    const auto n = points.size();
    auto at = [&](size_t i) { return points.begin()[i % n]; };
    auto normal = [](Point line) {
      return glm::normalize(Point{-line.y, line.x});
    };
    auto first = m.start();
    for (size_t k = 0; k < n; ++k) {
      auto q = at(k);
      auto a = normal(q - at(k + n - 1));
      auto b = normal(at(k + 1) - q);
      if (!closed && k == 0)
        a = b;
      if (!closed && k + 1 == n)
        b = a;
      auto edge = (a + b) * (5.15 / (1. + glm::dot(a, b)));
      for (double side : {-1., 1.}) {
        auto pt = (q + edge * side) * unit;
        if (d == 9)
          pt = -pt; // Rotate the six without mirroring it.
        m.vertex({pt.x, 0., pt.y}, -Y, X, pt, china);
      }
      if (k || closed) {
        unsigned u = first + 2 * unsigned((k + n - 1) % n);
        unsigned v = first + 2 * unsigned(k);
        m.triangle(u, v, v + 1);
        m.triangle(u, v + 1, u + 1);
      }
    }
  };
  switch (d) {
  case 0:
    path({{-25, 0}, {-24, -22}, {-21, -32}, {-16, -39}, {-9, -43},
          {0, -45}, {9, -43},   {16, -39},  {21, -32},  {24, -22},
          {25, 0},  {24, 22},   {21, 32},   {16, 39},   {9, 43},
          {0, 45},  {-9, 43},   {-16, 39},  {-21, 32},  {-24, 22}},
         true);
    break;
  case 1:
    path({{-18, 29}, {5, 43}, {5, -45}});
    path({{-19, -45}, {25, -45}});
    break;
  case 2:
    path({{-24, 24},
          {-21, 34},
          {-14, 41},
          {-5, 45},
          {5, 45},
          {14, 42},
          {21, 35},
          {24, 26},
          {23, 15},
          {18, 6},
          {-23, -44},
          {28, -44}});
    break;
  case 3:
    path({{-24, 35},
          {-14, 42},
          {-3, 45},
          {9, 44},
          {18, 39},
          {23, 31},
          {23, 21},
          {19, 12},
          {9, 5},
          {-5, 2}});
    path({{-5, 2},
          {10, 1},
          {20, -5},
          {25, -14},
          {25, -26},
          {20, -36},
          {10, -43},
          {-1, -45},
          {-13, -43},
          {-25, -35}});
    break;
  case 4:
    path({{15, -50}, {15, 45}});
    path({{14, 45}, {-25, -15}, {31, -15}});
    break;
  case 5:
    path({{25, 44},
          {-18, 44},
          {-22, 3},
          {-9, 9},
          {5, 10},
          {16, 6},
          {23, -3},
          {26, -15},
          {24, -28},
          {18, -37},
          {8, -43},
          {-4, -45},
          {-16, -42},
          {-25, -35}});
    break;
  case 6:
  case 9:
    path({{19, 41},   {8, 45},    {-3, 44},   {-13, 38}, {-21, 26}, {-25, 9},
          {-25, -17}, {-22, -30}, {-16, -38}, {-7, -44}, {4, -45},  {15, -41},
          {22, -33},  {25, -23},  {25, -13},  {21, -3},  {13, 4},   {3, 7},
          {-7, 6},    {-17, 1},   {-25, -8}});
    break;
  case 7:
    path({{-27, 44}, {23, 44}, {-12, -48}});
    break;
  case 8:
    path({{0, 3},
          {12, 6},
          {20, 12},
          {24, 21},
          {22, 33},
          {15, 41},
          {5, 45},
          {-5, 45},
          {-15, 41},
          {-22, 33},
          {-24, 21},
          {-20, 12},
          {-12, 6}},
         true);
    path({{0, 3},
          {13, 0},
          {23, -8},
          {27, -20},
          {25, -31},
          {18, -40},
          {7, -45},
          {-7, -45},
          {-18, -40},
          {-25, -31},
          {-27, -20},
          {-23, -8},
          {-13, 0}},
         true);
    break;
  }
}

} // namespace

// The same enamel work marks the address and the floor landing.
// A fixed cell count retains leading zeroes, including at address 0000.
void plaque(const Maker &m, Id number, unsigned digits, double pitch) {
  auto face = m.at({}, X, -Y);
  auto size = plaqueSize(digits, pitch);
  double w = size.x * .5, h = size.y * .5;
  face.soft({0., 0., .006}, {w * 2., h * 2., .012}, .014, brass);
  face.soft({0., 0., .011}, {w * 2. - .012, h * 2. - .012, .006}, .009, ink);
  for (double side : {-1., 1.}) {
    auto screw = face.at({side * (w - .017), 0., .014});
    screw.turn({}, {{.0058, 0.}, {.0052, .002}, {.0038, .0031}}, brass, 10);
    screw.panel({0., 0., .0032}, X * .006, Y * .0012, ink);
  }
  for (unsigned i = 0; i < digits; ++i) {
    auto center = Vec{(.5 * (digits - 1) - i) * pitch, -.0148, 0.};
    numeral(m.at(center), unsigned(number % 10), pitch);
    number /= 10;
  }
}

// The housing sits on the pier. Only the inlaid push button moves.
// In this frame Z points out towards the visitor.
void intercom(Shell &part, Vec button, bool powered) {
  Fitout plate, cap;
  plate.mesh = std::move(part.fittings);
  auto m = Maker{plate}.at(button, X, -Y);
  constexpr Paint rim{{.58, .325, .103}, Finish::Brushed, .26f};
  constexpr Paint panel{{.048, .063, .064}, Finish::Steel, .375f};
  constexpr Paint slot{{.003, .004, .005}, Finish::Plaster, .85f};
  m.soft({0., .034, -.04}, {.149, .246, .042}, .015, iron);
  m.soft({0., .034, -.018}, {.144, .241, .013}, .013, rim);
  m.soft({0., .034, -.012}, {.137, .234, .008}, .011, panel);
  // Staggered lengths and angled lips keep the sound slots legible in raking
  // light.
  for (int i = 0; i < 6; ++i) {
    auto width = .099 - .0025 * std::abs(2 * i - 5);
    auto q = Vec{0., .068 + .009 * i, -.0075};
    m.panel(q, X * width, Y * .0046, slot);
    auto a = q - X * (width * .5) + Y * .0023;
    auto b = a + X * width, edge = Y * .0016 + Z * .0008;
    m.quad(a, b, b + edge, a + edge, rim);
  }
  for (double x : {-.052, .052})
    for (double y : {-.067, .135}) {
      auto fix = m.at({x, y, -.008});
      fix.turn({}, {{.0041, 0.}, {.0038, .0013}, {.0027, .0020}}, rim, 8);
      fix.panel({0., 0., .0022}, X * .0046, Y * .0009, slot);
    }
  // The illuminated ring remains fixed when the spring is compressed.
  Paint ring{
      {.812, .561, .28}, powered ? Finish::Luminous : Finish::Ceramic, .34f};
  // Raise the bezel by the stroke so the back of the plunger has
  // 1 mm of clearance to the solid plate even at full compression.
  constexpr double seat = -.008 - bellTravel;
  auto bezel = m.at(Z * bellTravel);
  auto key = Maker{cap}.at(button, X, -Y).at(Z * bellTravel);
  bezel.turn({}, {{.040, seat}, {.040, -.005}, {.037, -.002}, {.034, -.0018}},
             rim, 24, false);
  bezel.turn({}, {{.034, -.0018}, {.030, -.0018}}, ring, 24, false);
  bezel.turn({}, {{.030, -.0018}, {.0275, -.0027}, {.0275, seat}}, slot, 24,
             false);
  key.turn({}, {{.026, -.007}, {.026, .0015}, {.024, .004}, {.021, .005}}, rim,
           24);
  key.turn({}, {{.021, .0049}, {.020, .0059}}, panel, 24);
  // Inlaid chime and clapper.
  auto sign = key.at({0., 0., .0062});
  sign.quad({-.009, -.005, 0.}, {.009, -.005, 0.}, {.006, .006, 0.},
            {-.006, .006, 0.}, china);
  sign.quad({-.006, .006, 0.}, {.006, .006, 0.}, {.002, .009, 0.},
            {-.002, .009, 0.}, china);
  sign.panel({0., -.006, 0.}, X * .021, Y * .002, china);
  sign.panel({0., .010, 0.}, X * .003, Y * .002, china);
  sign.panel({0., -.0095, 0.}, X * .005, Y * .003, china);
  part.bell = std::move(cap.mesh);
  part.fittings = std::move(plate.mesh);
}
} // namespace omg::city::home::craft
