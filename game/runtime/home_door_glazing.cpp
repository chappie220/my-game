#include "game/runtime/home_joinery.hpp"

namespace omg::city::home::joinery {
namespace {
constexpr Paint clear{{.31, .54, .62}, Finish::Glass, .075f};
constexpr Paint reed{{.27, .50, .53}, Finish::ReededGlass, .16f};
constexpr Paint satin{{.56, .60, .58}, Finish::Brushed, .32f};
constexpr Paint petrol{{.031, .089, .085}, Finish::Lacquer, .37f};
constexpr Paint navy{{.024, .053, .086}, Finish::Lacquer, .38f};
constexpr Paint oxide{{.203, .061, .029}, Finish::Lacquer, .53f};

// A through stile or rail, with a small eased edge along the grain.
void extrusion(const Maker &m, Vec size, Paint p) {
  const double x = size.x * .5, y = size.y * .5, length = size.z, e = .002;
  std::array<Vec, 8> section{{{-x + e, -y, 0},
                              {x - e, -y, 0},
                              {x, -y + e, 0},
                              {x, y - e, 0},
                              {x - e, y, 0},
                              {-x + e, y, 0},
                              {-x, y - e, 0},
                              {-x, -y + e, 0}}};
  m.cap(section, false, p);
  for (size_t i = 0; i < section.size(); ++i) {
    auto a = section[i], b = section[(i + 1) % section.size()];
    m.quad(a, b, b + Z * length, a + Z * length, p);
  }
  for (auto &v : section)
    v += Z * length;
  m.cap(section, true, p);
}

struct Leaf {
  const Maker &frame, &glass;
  double half, span;
  Paint stock, trim;

  void rail(double lo, double hi, double inset = 0.) const {
    auto m = frame.at({span, 0., (hi + lo) * .5}, Z, -X);
    extrusion(m, {hi - lo, (half - inset) * 2., span * 2.}, stock);
  }

  // Mitred beads slope from both faces to the gasket in the centre plane.
  void opening(double lo, double hi) const {
    for (double side : {-1., 1.}) {
      auto loop = [&](double inset, double depth) {
        auto x = span - inset, y = side * depth;
        std::array<Vec, 4> p{{{-x, y, lo + inset},
                              {x, y, lo + inset},
                              {x, y, hi - inset},
                              {-x, y, hi - inset}}};
        if (side > 0.)
          std::reverse(p.begin(), p.end());
        return p;
      };
      // A slight lap seats the moulding inside the stile or rail. Butting
      // against its long edge leaves a visible seam at oblique angles.
      auto last = loop(-.0015, half - .0065);
      auto step = [&](double inset, double depth, Paint finish) {
        auto next = loop(inset, depth);
        for (unsigned i = 0; i < 4; ++i) {
          auto k = (i + 1) % 4;
          frame.quad(last[i], last[k], next[k], next[i], finish);
        }
        last = next;
      };
      step(.004, half - .005, recess);
      step(.014, half - .005, stock);
      step(.018, half - .002, trim);
      step(.022, half - .002, trim);
      step(.030, .006, stock);
      step(.035, .004, graphite);
      step(.035, 0., recess);
    }
  }

  void pane(double x0, double x1, double bottom, double top, Paint kind) const {
    glass.panel({(x0 + x1) * .5, 0., (top + bottom) * .5}, X * (x1 - x0),
                Z * (top - bottom), kind);
  }

  // Thin glazing bars project equally on both sides of the glass.
  void bar(Vec a, Vec b, double width, Paint p) const {
    auto u = glm::normalize(b - a);
    auto bar = frame.at(a, glm::cross(Y, u), u);
    extrusion(bar, {width, .023, glm::length(b - a)}, p);
  }
};

// A semicircular brass hub and radial muntins form a sunburst fanlight.
// The outer ends meet the sloping bead, including on narrower door leaves.
void fanlight(int pairs, const Leaf &s, double lo, double hi) {
  s.opening(lo, hi);
  const double a = s.span - .035, bottom = lo + .035, top = hi - .035;
  s.pane(-a, a, bottom, top, reed);
  const double radius = .079;
  auto hub = s.frame.at(Z * bottom, X, -Y);
  Vec previous{radius, 0., 0.};
  for (unsigned i = 1; i <= 16; ++i) {
    double angle = std::numbers::pi * i / 16.;
    Vec p{radius * std::cos(angle), radius * std::sin(angle), 0.};
    for (double side : {-1., 1.}) {
      Vec z = side * .014 * Z;
      Vec a0 = side > 0 ? previous : p, a1 = side > 0 ? p : previous;
      hub.quad(a0 + z, a1 + z, a1 * .79 + z, a0 * .79 + z, bright);
      hub.quad(a0 * .79 + z, a1 * .79 + z, a1 * .71 + z * .5, a0 * .71 + z * .5,
               bronze);
    }
    Vec w = Z * .014;
    hub.quad(previous - w, p - w, p + w, previous + w, bronze);
    hub.quad(p * .71 - w * .5, previous * .71 - w * .5, previous * .71 + w * .5,
             p * .71 + w * .5, bronze);
    previous = p;
  }
  for (int i = -pairs; i <= pairs; ++i) {
    auto angle = i * std::numbers::pi / (2 * (pairs + 1));
    auto dir = std::sin(angle) * X + std::cos(angle) * Z;
    auto reach = (top - bottom) / dir.z;
    if (i)
      reach = std::min(reach, a / std::abs(dir.x));
    s.bar(Z * bottom + dir * (radius - .004), Z * bottom + dir * (reach + .005),
          .015, bronze);
  }
}

void sidePanes(const Leaf &s, double lo, double hi, bool civic) {
  s.opening(lo, hi);
  auto a = s.span - .035, b = a * (civic ? .54 : .73);
  auto bottom = lo + .035, top = hi - .035;
  s.pane(-b, b, bottom, top, clear);
  for (double side : {-1., 1.}) {
    auto x = side * b;
    s.pane(side < 0 ? -a : b, side < 0 ? -b : a, bottom, top, reed);
    double width = civic ? .034 : .018;
    s.bar({x, 0., bottom - .009}, {x, 0., top + .009}, width, s.stock);
    for (double face : {-1., 1.})
      s.frame.box({x, face * .0125, (top + bottom) * .5},
                  {.006, .002, top - bottom}, s.trim);
    // Cut the short muntins to the edge of the central light.
    for (double z : {bottom + .115, top - .115})
      s.bar({x + side * width * .5, 0., z}, {side * (a + .009), 0., z}, .012,
            s.trim);
  }
}
} // namespace

GlazedOpening glazedOpening(const Joinery &j, Use use, Id design) {
  const bool shop = use == Use::Shop, civic = use == Use::Civic,
             factory = use == Use::Factory;
  if (!shop && !civic && !factory && use != Use::Office)
    throw std::invalid_argument("unsupported glazed entrance program");
  double stile = shop ? .141 : .132;
  auto top = j.height - (shop ? .131 : .106);
  auto low = shop ? .394 : factory ? 1.171 : civic ? .292 : .207;
  auto stock = shop      ? j.timber
               : civic   ? petrol
               : factory ? tint(graphite, 2.4f)
                         : graphite;
  if (!shop && (design & 16u))
    stock = factory ? oxide : navy;
  stock = tint(stock, .90f + .055f * float(design % 5));
  return {stock, stile, low, top};
}

void glazedEntry(const Joinery &j, const Maker &frame, const Maker &glass,
                 Use use, Id design) {
  if (j.d.from || !(j.width >= .70 && j.height >= 1.85 && j.half >= .015) ||
      !std::isfinite(j.width + j.height + j.half) || &frame.fit == &glass.fit)
    throw std::invalid_argument("invalid glazed entrance");
  constexpr double foot = .012;
  const bool shop = use == Use::Shop, civic = use == Use::Civic,
             factory = use == Use::Factory;
  auto [stock, stile, low, top] = glazedOpening(j, use, design);
  double a = j.width * .5 - stile;
  Leaf s{frame, glass, j.half, a, stock, shop || civic ? bronze : satin};
  for (double side : {-1., 1.}) {
    auto post = frame.at({side * (a + stile * .5), 0., foot});
    extrusion(post, {stile, j.half * 2., j.height - foot}, stock);
  }
  constexpr double inset = .003;
  s.rail(foot, low, inset);
  s.rail(top, j.height);
  // The kick plate is let into the bottom rail between the stiles.
  for (double side : {-1., 1.}) {
    auto face = frame.at({0., side * (j.half - inset), .098}, X, side * Y);
    face.box({0., 0., .001}, {2. * a - .034, .112, .002}, s.trim);
    for (double x : {-a + .039, a - .039})
      for (double y : {-.037, .037})
        face.turn({x, y, .002}, {{.005, 0.}, {.003, .0009}}, graphite, 6);
    face.box({0., -side * .073, .0008}, {2. * a - .034, .006, .0016}, s.trim);
  }

  if (shop) {
    auto split = top - a - .052;
    sidePanes(s, low, split - .063, false);
    s.rail(split - .063, split);
    fanlight(design % 4 == 0 ? 1 : 2, s, split, top);
  } else if (civic) {
    sidePanes(s, low, top, true);
  } else if (factory) {
    s.opening(low, top);
    s.pane(-a + .035, a - .035, low + .035, top - .035, clear);
    for (double t : {.21, .5, .79}) {
      auto z = glm::mix(low, top, t);
      s.bar({-a + .028, 0., z}, {a - .028, 0., z}, .023, s.trim);
    }
    for (double side : {-1., 1.})
      for (int i = -2; i <= 2; ++i)
        frame.box({i * a * .34, side * (j.half - inset + .001), .596},
                  {.036, .002, .652}, graphite);
  } else {
    s.opening(low, .975);
    s.pane(-a + .035, a - .035, low + .035, .94, reed);
    s.rail(.975, 1.074, inset);
    s.opening(1.074, top);
    // A reeded band is visible at eye level even in a long, bright hall.
    // All three lights share their edges rather than stacking alpha.
    s.pane(-a + .035, a - .035, 1.109, 1.341, clear);
    s.pane(-a + .035, a - .035, 1.341, 1.415, reed);
    s.pane(-a + .035, a - .035, 1.415, top - .035, clear);
    for (double side : {-1., 1.})
      frame.box({0., side * (j.half - inset + .001), 1.0245},
                {2. * a - .014, .002, .032}, s.trim);
  }
}
} // namespace omg::city::home::joinery
