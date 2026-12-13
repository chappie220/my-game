#include "game/runtime/home_joinery.hpp"

namespace omg::city::home {
namespace {
using namespace joinery;
void casingFace(const Maker &m, double half, double height, double y,
                double side, bool external, Paint trim) {
  auto layer = [&](double lo, double hi, double dist, double depth,
                   Paint finish) {
    double face = y + side * (dist + depth * .5);
    for (auto s : {-1., 1.})
      m.box({s * (half + (lo + hi) * .5), face, (height + hi) * .5},
            {hi - lo, depth, height + hi}, finish);
    m.box({0., face, height + (hi + lo) * .5},
          {2. * (half + lo), depth, hi - lo}, finish);
  };
  if (external) {
    layer(0., .148, 0., .042, graphite);
    layer(.012, .125, .042, .015, trim);
    layer(.013, .022, .057, .003, bronze);
    layer(.114, .12, .057, .004, bronze);
    layer(.131, .146, .042, .006, graphite);
  } else {
    layer(0., .076, 0., .022, casing);
    layer(.012, .052, .022, .005, tint(casing, 1.08f));
    layer(.058, .073, .022, .010, casing);
  }
}
void sidelights(const Maker &m, const Maker &glass, const Joinery &j,
                Paint trim, Use use) {
  const double end = j.d.closed.size().x * .5;
  const double a = j.d.passage().size().x * .5;
  const double passage = j.d.passage().size().z, head = j.d.closed.size().z;
  auto light = [&](double x0, double x1, double z0, double z1) {
    if (x1 - x0 < .060 || z1 - z0 < .060)
      return;
    double x = (x0 + x1) * .5, z = (z0 + z1) * .5;
    for (double s : {-1., 1.}) {
      double y = -.01 + s * .015;
      for (double u : {x0, x1})
        m.box({u, y, z}, {.013, .018, z1 - z0}, bronze);
      for (double h : {z0, z1})
        m.box({x, y, h}, {x1 - x0, .018, .013}, bronze);
      // Horizontal glazing bars on the sidelights follow the lock rail.
      if (use == Use::Office || use == Use::Factory) {
        m.box({x, y, z}, {x1 - x0, .022, .014}, graphite);
      } else if (z1 - z0 > 1.2)
        for (double h : {.394, 1.012, 1.692})
          m.box({x, y, h}, {x1 - x0, .022, .016}, graphite);
      else
        for (double u : {-.481, -.402, .402, .481})
          m.box({u, y, z}, {.011, .022, z1 - z0}, graphite);
    }
    glass.panel({x, -.01, z}, X * (x1 - x0), Z * (z1 - z0),
                {{.267, .529, .512},
                 use == Use::Shop ? Finish::Glass : Finish::ReededGlass,
                 .16f});
  };
  constexpr double frame = .046;
  for (double s : {-1., 1.}) {
    m.box({s * (a + .5 * frame), -.027, passage * .5}, {frame, .111, passage},
          trim);
    m.box({s * (end - .015), -.027, passage * .5}, {.03, .111, passage}, trim);
    auto x0 = a + frame, x1 = end - .03, mid = (x0 + x1) * .5;
    m.box({s * mid, -.027, .078}, {x1 - x0, .111, .156}, graphite);
    light(s * mid - (x1 - x0) * .5, s * mid + (x1 - x0) * .5, .156, passage);
  }
  m.box({0., -.027, passage + .023}, {2. * end, .111, .046}, trim);
  m.box({0., -.027, head - .015}, {2. * end, .111, .03}, trim);
  for (double s : {-1., 1.})
    m.box({s * (end - .015), -.027, (head + passage + .016) * .5},
          {.03, .111, head - passage - .076}, trim);
  light(-end + .03, end - .03, passage + .046, head - .03);
}

void rebate(const Maker &m, const Joinery &j, double depth) {
  auto a = j.d.passage().size()[j.d.from ? 1 : 0] * .5;
  auto h = j.d.passage().size().z;
  auto back = j.half - depth;
  double leading = -j.half - .021;
  for (double s : {-1., 1.}) {
    m.box({s * (a - .008), leading, h * .5}, {.016, .033, h}, darkOak);
    m.box({s * (a - .007), -j.half - .003, h * .5}, {.014, .005, h}, recess);
  }
  m.box({0., leading, h - .009}, {2. * a - .032, .033, .018}, darkOak);
  m.box({0., -j.half - .003, h - .007}, {2. * a - .028, .005, .014}, recess);
  // Rubber sill, flush threshold and hinge sleeves fixed to the jamb.
  m.box({0., (j.half + back) * .5, .004}, {a * 2., depth, .008},
        j.d.from ? reveal : graphite);
  if (!j.d.from)
    for (double dy : {.012, .036, .060})
      m.box({0., back + dy, .009}, {a * 2., .004, .002}, bronze);
  for (double z : {.233, 1.08, j.height - .212}) {
    m.box({j.axis + j.hand * .017, j.half + .0017, z}, {.034, .0034, .10},
          bronze);
    for (double side : {-1., 1.})
      m.turn({j.axis, j.pin, z + side * .037}, {{.008, -.013}, {.008, .013}},
             bronze, 10);
  }
  auto x = -j.hand * (a - .0008);
  m.box({x, 0., 1.025}, {.0016, .038, .132}, bronze);
  m.box({x + j.hand * .001, 0., 1.025}, {.001, .019, .032}, recess);
}
} // namespace

joinery::Paint joinery::casingFinish(const Building &b) {
  auto surround = darkOak;
  if (b.use == Use::Office || b.use == Use::Factory)
    surround = {{.08, .102, .117}, Finish::Steel, .33f};
  else if (b.use == Use::Civic)
    surround = {{.019, .045, .058}, Finish::Lacquer, .39f};
  else if (b.use == Use::Shop)
    surround = {{.079, .132, .088}, Finish::Lacquer, .37f};
  else if (b.designKey() % 3 == 1)
    surround = casing;
  else if (b.designKey() % 3 == 2)
    surround = graphite;
  return surround;
}

void doorFrame(Mesh &trim, Mesh &panes, const Door &d, double depth,
               const Building &b) {
  joinery::Joinery j(d, b.designKey());
  Fitout frame, glass;
  std::swap(frame.mesh, trim);
  std::swap(glass.mesh, panes);
  auto m = j.make(frame);
  auto w = d.closed.size()[d.from ? 1 : 0] * .5;
  auto h = d.closed.size().z;
  auto surround = joinery::casingFinish(b);
  casingFace(m, w, h, j.half - depth, -1, !d.from, surround);
  casingFace(m, w, h, j.half, 1, false, casing);
  if (!d.from)
    sidelights(m, j.make(glass), j, surround, b.use);
  rebate(m, j, depth);
  std::swap(frame.mesh, trim);
  std::swap(glass.mesh, panes);
}
} // namespace omg::city::home
