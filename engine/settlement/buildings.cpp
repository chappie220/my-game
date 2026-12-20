#include "engine/settlement/balcony.hpp"
#include "engine/settlement/building_profile.hpp"
#include "engine/settlement/envelope.hpp"
#include "engine/settlement/city_style.hpp"
#include "engine/settlement/glazing.hpp"
#include <algorithm>
#include <cassert>
#include <array>
#include <cmath>
#include <tuple>

namespace omg::city {
double balconyDepth(const Building &b) {
  return b.style ? 1.04 + .22 * b.style->balcony - .12 * b.style->coastal : 1.16;
}

namespace {
using D = glm::dvec3;
using V = glm::vec3;
struct LotProgram {
  Use use;
  double width, depth, storey;
  unsigned floors;
  Roof roof;
  double court, coverage;
};
Use standardUse(const Parcel &p, Kind kind) {
  switch (p.zone) {
  case Zone::Commercial:
    return p.id % 3 ? Use::Shop : Use::Office;
  case Zone::Public:
    return Use::Civic;
  case Zone::Industrial:
    return Use::Factory;
  case Zone::Mixed:
    return p.id % 2 ? Use::Shop : Use::Apartment;
  case Zone::Residential:
    return (kind == Kind::Urban || kind == Kind::Town) && p.id % 3
               ? Use::Apartment
               : Use::House;
  case Zone::Agricultural:
    return Use::House;
  }
  throw std::invalid_argument("unknown parcel use");
}
// Lot coverage leaves a continuous unbuilt share for the forecourt, loading
// and communal space. The cohort shares a height band and finish.
LotProgram program(const Parcel &p, Kind kind) {
  const double intensity = std::clamp(p.intensity, 0., 1.);
  const auto levels = [&](unsigned n) {
    return unsigned(std::round(n * intensity));
  };
  // Derive the mass from usable frontage, rear depth and exposure.
  // Adjacent plots share a street character without sharing one envelope.
  double span = std::clamp((p.frontage - 12.) / 24., 0., 1.);
  double rear = std::clamp((p.area / p.frontage - 14.) / 21., 0., 1.);
  auto facing = glm::normalize(p.boundary[1] - p.boundary[0]);
  double sun = std::max(0., facing.x);
  switch (p.form) {
  case Form::Tower:
    return {Use::Apartment,
            14. + 7. * span,
            13. + 4. * rear,
            3.2,
            12 + levels(5) + unsigned(2 * rear + sun) + unsigned(p.id % 3),
            Roof::Flat,
            6. + .8 * sun,
            .34};
  case Form::Housing:
    // At the fringe mix low courtyard houses and short walk-ups, using
    // frontage and wind exposure to break up paired apartment slabs.
    if (intensity <= .35 && (span < .50 || facing.x < -.45))
      return {Use::House,
              9. + 8. * span,
              8. + 6. * rear,
              3.2,
              1 + unsigned(rear + sun > .58),
              span < .45 ? Roof::Gable : Roof::Hip,
              4. + 2. * rear,
              .33};
    return {Use::Apartment,
            16. + 11. * span,
            11. + 5. * rear,
            3.1,
            3 + levels(4) + unsigned(2 * span + sun),
            Roof::Flat,
            4.6 + rear,
            .53};
  case Form::OldTown:
    return {p.id % 3 ? Use::Apartment : Use::Shop,
            19,
            13. + 7. * rear,
            3.4,
            2 + levels(2) + unsigned(p.id % 3),
            Roof::Flat,
            2.3,
            .68};
  case Form::Boulevard:
    if (p.frontage >= 19 && intensity > .5)
      return {Use::Office, 26, 21, 3.7, 3 + levels(4) + unsigned(4 * span),
              Roof::Flat,  3,  .68};
    return {Use::Shop,
            24,
            14. + 6. * rear,
            3.8,
            1 + levels(2) + unsigned(2 * rear),
            Roof::Flat,
            2.3,
            .72};
  case Form::Civic:
    return {Use::Civic, 28, 19, 4.1, 2 + levels(2), Roof::Hip, 6, .45};
  case Form::Waterfront: {
    // A wider lot can carry a low shore-facing wing. On narrower or
    // wetter sites reduce the span and keep a larger open apron.
    double exposure = std::clamp(p.terrain.flood, 0., 1.);
    bool wing = span > .54 && rear < .60;
    bool cottage = !wing && (p.frontage < 19. || (p.id % 3 == 0 && rear > .25));
    if (cottage)
      return {Use::House,
              6.6 + 4. * span,
              7. + 5. * rear,
              3.25,
              exposure > .5 || span < .24 ? 1u : 2u,
              Roof::Gable,
              5. + 3. * exposure,
              .26};
    return {Use::Apartment,
            wing ? 13. + 9. * span : 9. + 8. * span,
            wing ? 7.5 + 3. * rear : 8. + 9. * rear,
            3.3,
            2 + levels(1) + unsigned(sun + rear > .66 + exposure),
            wing ? Roof::Hip : Roof::Flat,
            4.8 + 2.8 * exposure,
            .34 - .06 * exposure};
  }
  case Form::Hillside: {
    // Narrow on the uphill side, spread along the contour. A compact
    // two-storey house leaves a deeper garden than a single-storey wing.
    double grade = std::clamp(p.terrain.slope / .09, 0., 1.);
    bool compact = p.frontage < 22. || (span + intensity - .48 * grade < .98);
    return {Use::House,
            compact ? 7.8 + 4. * span : 11. + 8. * span,
            compact ? 9. + 6. * rear : 7.5 + 3. * rear,
            3.2,
            compact && grade < .89 ? 2u : 1u,
            compact ? Roof::Gable : Roof::Hip,
            4. + 2. * grade,
            .31};
  }
  case Form::Standard:
    break;
  case Form::Park:
    throw std::invalid_argument("building in public open space");
  }
  constexpr LotProgram types[] = {
      {Use::House, 11, 13, 3.1, 2, Roof::Gable, 3.5, .65},
      {Use::Apartment, 14, 17, 3.2, 4, Roof::Flat, 3.5, .6},
      {Use::Shop, 15, 15, 3.8, 2, Roof::Flat, 3.5, .68},
      {Use::Office, 15, 18, 3.6, 5, Roof::Flat, 3.5, .65},
      {Use::Factory, 23, 24, 5.8, 1, Roof::Gable, 6, .6},
      {Use::Civic, 18, 18, 3.9, 2, Roof::Hip, 4, .55}};
  auto result = types[unsigned(standardUse(p, kind))];
  if (result.use != Use::Factory && p.id % 3 == 0)
    --result.floors;
  if (result.use == Use::House && p.id % 4 == 0)
    result.roof = Roof::Hip;
  return result;
}
Point left(Point p) { return {-p.y, p.x}; }
struct Choice {
  double recess, offset, scale;
};
// A frontage-parallel rectangle fits iff both end sections satisfy every
// inward half-plane. The door must project back onto the usable street edge.
Polygon fit(const Parcel &lot, const LotProgram &spec, Point u, Point v,
            double front, Choice choice, double width) {
  double best = 0;
  Polygon result;
  const double minSide = spec.floors >= 12 ? 12 : spec.floors >= 5 ? 7. : 5.;
  const double offset =
      std::min({front * .7, glm::dot(lot.access - lot.boundary[0], u) - 1.,
                glm::dot(lot.boundary[1] - lot.access, u) - 1.});
  for (double d = spec.depth * choice.scale; d >= minSide; d -= .75) {
    double lo = -lot.frontage, hi = lot.frontage;
    for (size_t i = 0; i < lot.buildable.size(); ++i) {
      auto a = lot.buildable[i],
           b = lot.buildable[(i + 1) % lot.buildable.size()];
      Point n = left(b - a);
      double scale = glm::dot(u, n);
      double c = glm::dot(a - lot.access - front * v, n) -
                 std::min(0., glm::dot(d * v, n));
      if (scale > 1.e-9)
        lo = std::max(lo, c / scale);
      else if (scale < -1.e-9)
        hi = std::min(hi, c / scale);
      else if (c > 1.e-8) {
        hi = lo;
        break;
      }
    }
    double w = std::min({width * choice.scale, hi - lo, 2 * (hi + offset),
                         2 * (offset - lo), spec.coverage * lot.area / d});
    if (w < minSide || w * d <= best)
      continue;
    const double lower = std::max(lo + .5 * w, -offset);
    const double upper = std::min(hi - .5 * w, offset);
    double mid =
        std::clamp(choice.offset * offset, lower, std::max(lower, upper));
    auto center = lot.access + front * v + mid * u;
    auto a = center - .5 * w * u, b = center + .5 * w * u;
    result = {a, b, b + d * v, a + d * v};
    best = w * d;
  }
  return result;
}
bool suitable(Ground g) {
  return std::isfinite(g.height) && g.slope < .16 && g.water < .5 &&
         g.river < .5 && g.flood < .8 && g.stability > .28;
}
double rise(Roof roof, double width, unsigned floors,
            const std::optional<Architecture> &style) {
  if (roof == Roof::Flat)
    return floors >= 12 ? 2.8 : floors >= 5 ? 1.6 : .95;
  const double pitch =
      style ? .23 + .13 * style->insulation - .06 * style->coastal : .23;
  return std::clamp(pitch * width, 1.25, style ? 4.4 : 3.15);
}
// A positive gap on any rectangle normal certifies separation across the
// entire face. North-south neighbors need more sky exposure, tall buildings
// need a wider fire lane, and prevailing winds favor a cross-block gap.
bool clear(const Building &a, const Building &b, Point wind) {
  const auto &p = a.footprint, &q = b.footprint;
  auto delta = (p[0] + p[2] - q[0] - q[2]) * .5;
  if (glm::length(delta) < 1.e-6)
    return false;
  auto dir = glm::normalize(delta);
  double height = std::max(a.height, b.height);
  double south = dir.y > 0 ? b.height : a.height;
  double gap = std::max({2.6,
                         height > 30   ? 8.
                         : height > 16 ? 4.
                                       : 0.,
                         .12 * height + .22 * south * std::abs(dir.y) +
                             .9 * std::abs(glm::dot(dir, wind))});
  for (auto *outline : {&p, &q})
    for (int i : {1, 3}) {
      auto axis = glm::normalize((*outline)[i] - outline->front());
      auto radius = [&](const Polygon &shape) {
        return .5 * (std::abs(glm::dot(shape[1] - shape[0], axis)) +
                     std::abs(glm::dot(shape[3] - shape[0], axis)));
      };
      if (std::abs(glm::dot(delta, axis)) >= radius(p) + radius(q) + gap)
        return true;
    }
  return false;
}
// Avoid repeating the same roofline along a run of comparable bays.
// Work only within the canonical block order, never consult loaded pages.
unsigned skyline(std::span<const Building> group, const Polygon &footprint,
                 unsigned floors) {
  if (floors < 2 || floors == 12)
    return floors;
  auto center = (footprint[0] + footprint[2]) * .5;
  unsigned same = 0, lower = 0;
  for (auto &other : group) {
    auto &p = other.footprint;
    if (glm::distance(center, (p[0] + p[2]) * .5) > 42.)
      continue;
    auto similar = [&](unsigned i) {
      auto a = glm::distance(p[0], p[i]),
           b = glm::distance(footprint[0], footprint[i]);
      return std::min(a, b) >= .80 * std::max(a, b);
    };
    if (similar(1) && similar(3)) {
      same += other.floors == floors;
      lower += other.floors == floors - 1;
    }
  }
  return same > lower ? floors - 1 : floors;
}
struct Foundation {
  double low = 1e9, high = -1e9, stability = 1, table = 1e9;
  bool check(const Polygon &p, Point access, const Survey &survey) {
    auto x = p[1] - p[0], y = p[3] - p[0];
    unsigned nx = unsigned(std::ceil(glm::length(x) / 2)),
             ny = unsigned(std::ceil(glm::length(y) / 2));
    for (unsigned j = 0; j <= ny; ++j)
      for (unsigned i = 0; i <= nx; ++i) {
        auto g = survey(p[0] + x * (double(i) / nx) + y * (double(j) / ny));
        if (!suitable(g))
          return false;
        low = std::min(low, g.height);
        high = std::max(high, g.height);
        stability = std::min(stability, g.stability);
        table = std::min(table, g.groundwater);
      }
    auto door = (p[0] + p[1]) * .5;
    unsigned steps = unsigned(std::ceil(glm::distance(access, door)));
    for (unsigned i = 1; i <= steps; ++i)
      if (!suitable(survey(glm::mix(access, door, double(i) / steps))))
        return false;
    return high - low <= 1.65 && high - survey(door).height <= .94;
  }
};
// Keep a frontage-parallel loading or parking bay on one side of the
// entire entrance route. Test all four corners against the clipped parcel.
Polygon serviceBay(const Parcel &p, const Building &b, Point u, Point v,
                   const Survey &survey) {
  bool loading =
      b.use == Use::Shop || b.use == Use::Office || b.use == Use::Factory;
  double depth = loading ? 3. : 2.55, length = loading ? 7. : 5.45;
  if (b.apron < depth + .75)
    return {};
  for (double sign : {1., -1.}) {
    auto side = sign * u;
    double gap = 1.45 + std::max(0., glm::dot(b.entrance - p.access, side));
    auto a = p.access + gap * side + .35 * v;
    Polygon pad{a, a + length * side, a + length * side + depth * v,
                a + depth * v};
    if (sign < 0)
      std::ranges::reverse(pad);
    auto valid = [&](Point point) {
      for (size_t i = 0; i < p.boundary.size(); ++i) {
        auto q = p.boundary[i],
             n = left(
                 glm::normalize(p.boundary[(i + 1) % p.boundary.size()] - q));
        if (glm::dot(point - q, n) < .25)
          return false;
      }
      return suitable(survey(point));
    };
    if (std::ranges::all_of(pad, valid))
      return pad;
  }
  return {};
}
V finish(const Parcel &p, Use use) {
  constexpr V finishes[] = {{.8, .63, .41},  {.83, .78, .65}, {.49, .57, .53},
                            {.64, .36, .21}, {.75, .72, .58}, {.53, .6, .67}};
  if (use == Use::Office)
    return {.42, .56, .61};
  if (p.form == Form::Tower)
    return glm::mix(V{.86, .84, .79},
                    finishes[(p.id >> 4) % std::size(finishes)], .28f);
  if (p.form == Form::OldTown)
    return glm::mix(finishes[p.id % std::size(finishes)], V{.84, .8, .73},
                    .56f);
  if (p.form == Form::Housing)
    return glm::mix(finishes[1 + (p.block >> 8) % 2 * 3],
                    finishes[p.id % std::size(finishes)], .32f);
  return finishes[(p.id >> 7) % std::size(finishes)];
}
} // namespace
std::vector<Building> construct(const Layout &layout,
                                std::span<const Parcel> parcels,
                                const Survey &survey) {
  std::vector<Building> buildings;
  std::vector<const Parcel *> order;
  for (auto &p : parcels)
    if (p.form != Form::Park && p.boundary.size() >= 3 &&
        p.buildable.size() >= 3 && p.frontage >= 10 && p.area > 0 &&
        suitable(survey(p.access)))
      order.push_back(&p);
  // Resolve competing envelopes in a canonical order within each block.
  // Road reservations protect the other blocks even on isolated block loads.
  std::ranges::sort(order, {}, [](auto *p) {
    return std::tuple{p->block, p->form != Form::Tower, -p->area, p->id};
  });
  constexpr Choice choices[] = {{0, 0, 1},   {2.5, 0, 1}, {0, -1, .86},
                                {0, 1, .86}, {4, 0, .8},  {1, -1, .72},
                                {1, 1, .72}, {0, 0, .66}, {8, 0, .78}};
  size_t first = 0;
  Id block{};
  for (auto *lot : order) {
    const auto &p = *lot;
    if (block != p.block) {
      first = buildings.size();
      block = p.block;
    }
    auto edge = p.boundary[1] - p.boundary[0];
    if (!(glm::length(edge) >= 10))
      continue;
    auto u = glm::normalize(edge), v = left(u);
    // Reject a stale or corner access before fitting any entrance.
    if (std::abs(glm::dot(p.access - p.boundary[0], v)) > 1e-6 ||
        glm::dot(p.access - p.boundary[0], u) < 1. ||
        glm::dot(p.boundary[1] - p.access, u) < 1.)
      continue;
    auto spec = program(p, layout.kind);
    if (layout.architecture) {
      const auto &style = *layout.architecture;
      auto band = [&](const auto &probabilities, Id domain) {
        double t = double(derive(p.id, domain) >> 11) * 0x1p-53;
        return t < probabilities[0]                      ? -1
               : t < probabilities[0] + probabilities[1] ? 0
                                                         : 1;
      };
      // Sample the regional program before fitting so clearance, foundation
      // and neighbour checks see the proposed envelope.
      double scale = 1. + .14 * band(style.footprint, 606);
      spec.width *= scale;
      spec.depth *= scale;
      if (spec.use == Use::Factory)
        spec.court = std::max(3.75, spec.court);
      if (spec.use == Use::House || spec.use == Use::Apartment)
        spec.court += style.courtyard * 1.6 + style.coastal * .65;
      if (spec.use == Use::House || spec.use == Use::Apartment) {
        int step = band(style.height, 607) * (spec.floors >= 12 ? 2 : 1);
        spec.floors = unsigned(std::max(1, int(spec.floors) + step));
        if (spec.floors <= 4)
          spec.roof = double(derive(p.id, 608) >> 11) * 0x1p-53 < style.pitched
                          ? (style.timber > .25 ? Roof::Gable : Roof::Hip)
                          : Roof::Flat;
      }
    }
    const double breeze = std::abs(glm::dot(layout.wind, u));
    // Reserve lateral working space on the larger residential lots.
    double side = std::max(p.setback, p.form == Form::Tower     ? 6.
                                      : p.form == Form::Housing ? 3.5
                                                                : 0.);
    if (layout.architecture &&
        (spec.use == Use::House || spec.use == Use::Apartment))
      side += .45 * layout.architecture->balcony +
              .65 * layout.architecture->coastal;
    double width = std::min(spec.width, p.frontage - 2 * side - .65 * breeze);
    double court =
        std::max(p.setback + .15, spec.court) + .7 * std::max(v.y, 0.);
    if (spec.floors >= 12 && (width < 12 || spec.coverage * p.area < 144 ||
                              std::ranges::none_of(
                                  p.buildable,
                                  [&](Point q) {
                                    return glm::dot(q - p.access, v) >=
                                           court + 12.;
                                  }))) {
      spec.floors = 6;
      width = std::min(spec.width, p.frontage - 2 * p.setback - .65 * breeze);
    }
    // Keep shops on the street. For housing and civic buildings, fit
    // a garden approach inside the actual parcel before trying the
    // frontage. Preserve the full floor plate on deep plots. The first
    // alternative gives the next building room when opposing rows meet.
    double inset = 0.;
    bool compound = p.form == Form::Tower || p.form == Form::Housing ||
                    p.form == Form::Civic;
    bool garden = spec.use == Use::House || spec.use == Use::Apartment ||
                  spec.use == Use::Civic;
    if (garden && layout.rings >= 2) {
      auto rear = std::ranges::max(
          p.buildable, {}, [&](Point q) { return glm::dot(q - p.access, v); });
      double depth =
          std::min(glm::dot(rear - p.access, v), p.area / p.frontage);
      double spare = depth - court - .90 * spec.depth;
      inset =
          std::clamp(spare * (compound ? .85 : .65), 0., compound ? 18. : 7.);
      if (inset < 1.)
        inset = 0.;
    }
    // If a full-height program cannot satisfy the neighbours, try a
    // smaller, lower companion on the same plot before leaving it vacant.
    const unsigned alternatives = spec.floors >= 5 ? 2 : 1;
    const unsigned gardenTries = inset > 0 ? 2 : 0;
    for (unsigned k = 0; k < gardenTries + alternatives * std::size(choices);
         ++k) {
      auto choice = k < gardenTries
                        ? Choice{inset * (k ? .5 : 1.), 0., 1.}
                        : choices[(k - gardenTries) % std::size(choices)];
      if (k == gardenTries + std::size(choices)) {
        spec.floors = spec.floors >= 12 ? 6u : 3u;
        spec.depth = std::min(13., spec.depth);
        width = std::min(16., p.frontage - 2 * p.setback - .65 * breeze);
        court = std::max(p.setback + .25, 4.25);
      }
      if (k >= gardenTries && choice.recess > 4 && p.form != Form::Tower)
        continue;
      double front = court + choice.recess;
      auto corners = fit(p, spec, u, v, front, choice, width);
      if (corners.empty())
        continue;
      Foundation ground;
      if (!ground.check(corners, p.access, survey))
        continue;
      unsigned floors = spec.floors;
      // A dry terrace can carry a deeper foundation. Keep waterlogged
      // sites low, leave clearance above the local water table, and
      // reserve the foundation instead of permitting a basement here.
      bool deep = p.form != Form::Standard && ground.stability >= .385 &&
                  ground.stability < .55 && ground.table > 4.5 &&
                  ground.high - ground.low < 1.2;
      if (deep)
        floors = std::min(floors, ground.stability >= .405 ? 15u : 7u);
      else if (ground.stability < .52 || ground.table < 1.5)
        floors = std::min(floors, 2u);
      else if (floors >= 12 && ground.stability < .55)
        floors = 6;
      auto group = std::span(buildings).subspan(first);
      if (p.form != Form::Standard && spec.use != Use::Civic)
        floors = skyline(group, corners, floors);
      auto entrance = (corners[0] + corners[1]) * .5;
      double h = spec.storey * floors +
                 rise(spec.roof, glm::distance(corners[0], corners[1]), floors,
                      layout.architecture);
      Building b{derive(p.id, 210),
                 p.id,
                 spec.use,
                 std::move(corners),
                 entrance,
                 ground.high + .14,
                 h,
                 std::atan2(u.y, u.x),
                 ground.high - ground.low + (deep ? 3.1 : .65),
                 floors,
                 spec.roof,
                 finish(p, spec.use),
                 k,
                 front};
      if (layout.architecture) {
        const auto &style = *layout.architecture;
        b.style = style;
        auto finishColor = glm::mix(V{.75f, .69f, .56f}, V{.38f, .20f, .09f},
                                    float(style.timber));
        b.facade = glm::mix(b.facade, finishColor, .48f) *
                   float(.72 + .5 * style.lightness);
      }
      bool freight = layout.architecture && spec.use == Use::Factory;
      if (freight || (p.form != Form::Standard && p.frontage >= 15.)) {
        b.serviceBay = serviceBay(p, b, u, v, survey);
        if (b.serviceBay.empty() &&
            (freight || floors >= 12 ||
             (spec.use == Use::Office && p.frontage >= 21. && p.area > 400.)))
          continue;
      }
      if (!std::ranges::all_of(group, [&](auto &neighbor) {
            return clear(b, neighbor, layout.wind);
          }))
        continue;
      buildings.push_back(std::move(b));
      break;
    }
  }
  return buildings;
}
namespace {
// Oriented faces with a metric tangent basis. Colors are linear reflectance.
struct Shell {
  Mesh &m;
  Envelope *capture{};
  bool proxy{};
  void face(D a, D b, D c, V color, glm::vec2 surface = {0, .65f}) {
    if (capture)
      return;
    V t = V(glm::normalize(b - a)),
      n = V(glm::normalize(glm::cross(b - a, c - a)));
    for (auto q : {a, b, c}) {
      m.indices.push_back(unsigned(m.vertices.size()));
      m.vertices.push_back(
          {V(q),
           n,
           color,
           surface,
           {glm::dot(V(q - a), t), glm::dot(V(q - a), glm::cross(n, t))},
           {t, 1}});
    }
  }
  void quad(D a, D b, D c, D d, V color, glm::vec2 surface = {0, .65f},
            unsigned panes = 1) {
    if (capture)
      return;
    // A common chart keeps the room and frame coordinates continuous across
    // both triangles. Only glazing uses normalized, per-bay coordinates.
    const auto base = unsigned(m.vertices.size());
    const V normal(glm::normalize(glm::cross(b - a, c - a)));
    const V tangent(glm::normalize(b - a)), bitangent = glm::cross(normal, tangent);
    for (auto point : {a, b, c, d}) {
      const V delta(point - a);
      glm::vec2 uv{glm::dot(delta, tangent), glm::dot(delta, bitangent)};
      if (surface.y < 0)
        uv = {point == b || point == c ? float(panes) : 0.f,
              point == c || point == d ? 1.f : 0.f};
      m.vertices.push_back({V(point), normal, color, surface, uv, {tangent, 1}});
    }
    m.indices.insert(m.indices.end(), {base, base + 1, base + 2,
                                       base + 2, base + 3, base});
  }
};
// The architectural finish IDs share the standard mesh.frag vertex channel.
constexpr glm::vec2 cladding{0, 17}, stoneFinish{0, 18}, metal{0, 19}, brick{0, 20};
constexpr V iron{.041, .052, .063};
constexpr D up{0, 0, 1};
constexpr V stone{.21, .19, .17}, trim{.88, .81, .65}, glass{.052, .115, .16},
    slate{.075, .092, .11}, wood{.31, .105, .04};
using Deck = std::array<D, 4>;
Deck inset(const Deck &base, double left, double right, double front,
           double rear) {
  D u = base[1] - base[0], v = base[3] - base[0];
  return {base[0] + left * u + front * v, base[1] - right * u + front * v,
          base[2] - right * u - rear * v, base[3] + left * u - rear * v};
}
void terrace(Shell &shell, const Deck &lower, const Deck &upper, V color) {
  for (unsigned i = 0; i < 4; ++i) {
    auto j = (i + 1) % 4;
    shell.quad(lower[i], lower[j], upper[j], upper[i], color);
  }
}
void equipment(Shell &shell, const Deck &p, double height, Id seed, V tint) {
  auto box = [&](Deck base, double h, V wall) {
    for (unsigned i = 0; i < 4; ++i) {
      auto j = (i + 1) % 4;
      shell.quad(base[i], base[j], base[j] + h * up, base[i] + h * up, wall);
    }
    shell.quad(base[0] + h * up, base[1] + h * up, base[2] + h * up,
               base[3] + h * up, trim);
  };
  switch ((seed >> 7) % 4) {
  case 0:
    box(inset(p, .12, .45, .24, .24), height, tint);
    break;
  case 1:
    box(inset(p, .24, .24, .54, .11), height, tint);
    box(inset(p, .39, .38, .20, .60), height * .56, slate);
    break;
  case 2:
    box(inset(p, .36, .36, .24, .20), height, tint);
    break;
  default:
    box(inset(p, .57, .14, .12, .45), height, tint);
    box(inset(p, .18, .62, .16, .52), height * .72, stone);
    break;
  }
}
// The same opening, sill and pier schedule drives upper storeys and their
// distant analytic coverage. The street entrance still has its own bays.
struct WindowBand {
  bool masonry, fins;
  int count;
  double pier, sill, spandrel, opening;
  glm::vec2 proxy(double storey, glm::vec2 finish, bool balcony, bool stagger) const {
    // mesh.frag: the integer parts carry the opening width and glass flags.
    // Both fractional parts are tier coordinates, in units of one storey.
    float width = float(std::round(255. * opening));
    // The two end bays can alternate on successive floors.
    int flags = (fins ? 16 : 0) | (balcony ? (count << 6) | (stagger ? 8 : 0) : 0);
    return {(width + float(sill / storey)) / 256.f,
            finish.y - float(flags) - float(1. - spandrel / storey)};
  }
};
WindowBand windowBand(const Building &b, double length, double north, Id seed) {
  bool office = b.use == Use::Office;
  bool masonry = !office && b.floors < 7 && (seed & 512);
  if (b.style && !office && (b.style->insulation > .55 || b.style->timber > .5))
    masonry = true;
  bool fins = !masonry && (((seed & 1024) && (office || b.floors >= 5)) ||
                           (b.style && b.style->shade > .64));
  double spacing = office ? 2.7 : 2.6 + .4 * double((seed >> 3) % 5);
  double sill = office ? .54 : .78 + .16 * ((seed >> 4) % 4);
  if (b.style) {
    spacing *= 1. + .24 * b.style->insulation - .14 * b.style->shade;
    sill += .22 * b.style->insulation;
  }
  int count = std::max(2, int(length / spacing));
  double pier = office ? .16 : .44 + double((seed >> 9) % 4) * .19;
  double opening =
      masonry ? (north > .5 ? .38 : .57)
              : std::max(0., 1. - (pier * (count + 1) + .094 * count) / length);
  return {masonry, fins, count, pier, sill, office ? .41 : .67, opening};
}
glm::vec2 glassFinish(const Building &b, Id seed) {
  // A negative first channel denotes actual glazing geometry.
  return {-1.f, glassTag(b.use, unsigned((seed >> 17) & 3))};
}
struct Wall {
  Shell &shell;
  D origin, u, out;
  unsigned level, wall;
  void opening(const Building &b, unsigned k, unsigned bayIndex,
               const Deck &corners, bool door = false) const {
    auto *env = shell.capture;
    if (!env)
      return;
    const auto floor = level + k;
    auto id = derive(env->floors[floor].id, 961 + wall, bayIndex);
    bool operable = b.use != Use::Office && b.use != Use::Factory && floor < 12;
    Opening object{id, floor, wall, corners, out, door || operable};
    if (door)
      env->entrance = object;
    else
      env->windows.push_back(object);
  }
  D point(double x, double h, double z = 0) const {
    return origin + x * u + h * up + z * out;
  }
  void panel(double x, double y, double w, double h, V color, double z = 0,
             glm::vec2 surface = cladding) {
    shell.quad(point(x, y, z), point(x + w, y, z), point(x + w, y + h, z),
               point(x, y + h, z), color, surface);
  }
  void relief(double x, double y, double w, double h, V color, double z,
              glm::vec2 surface = cladding) {
    panel(x, y, w, h, color, z, surface);
    auto a = point(x, y), b = a + u * w, c = b + up * h, d = c - u * w;
    D t = out * z;
    shell.quad(d + t, c + t, c, d, color, surface);
    shell.quad(a, b, b + t, a + t, color, surface);
    shell.quad(a + t, d + t, d, a, color, surface);
    shell.quad(b, c, c + t, b + t, color, surface);
  }
  // The four returns join the exterior opening directly to the captured
  // pane. The sill catches sky light while the lintel stays in shadow.
  void recess(const Deck &pane, double depth) {
    const D t = out * depth;
    const auto &[a, b, c, d] = pane;
    shell.quad(a + t, b + t, b, a, trim * .65f, stoneFinish);
    shell.quad(b + t, c + t, c, b, slate, metal);
    shell.quad(c + t, d + t, d, c, iron, metal);
    shell.quad(d + t, a + t, a, d, slate, metal);
  }
  void glazing(const Building &b, unsigned k, unsigned bayIndex, double x,
               double y, double width, double height, glm::vec2 finish,
               double depth, unsigned panes) {
    Deck corners{point(x, y, -depth), point(x + width, y, -depth),
                 point(x + width, y + height, -depth), point(x, y + height, -depth)};
    opening(b, k, bayIndex, corners);
    shell.quad(corners[0], corners[1], corners[2], corners[3], glass, finish, panes);
    if (depth > 0)
      recess(corners, depth);
  }
  void deck(double x, double y, double width, double depth, double head, bool detailed, bool glazed) {
    const double left = x - .16, right = x + width + .16;
    relief(left, y - .18, right - left, .18, trim, depth, stoneFinish);
    if (!detailed) {
      // Beyond street range keep the three-sided silhouette of the guard.
      const double front = depth - .09;
      panel(left + .09, y, right - left - .18, 1.095, glass, front, metal);
      for (double end : {left + .09, right - .09}) {
        auto a = point(end, y), b = point(end, y, front);
        shell.quad(a, b, b + 1.095 * up, a + 1.095 * up, glass, metal);
      }
      return;
    }
    panel(left, y - .16, right - left, .028, stone, depth + .005, stoneFinish);
    // The survey shell is two-sided. Model flat steel pickets at their
    // stock width, with returns on the load-bearing posts and rail caps.
    balconyGuard(left, right, depth, [&](const GuardMember &m) {
      const auto [kind, across, l, r, a, b, z, top] = m;
      const V color = kind == GuardMember::Glass ? glass : iron;
      if (kind == GuardMember::Post || across)
        panel(l, y + z, r - l, top - z, color, b, metal);
      if (kind == GuardMember::Post || !across) {
        const double at = l < x + width * .5 ? l : r;
        auto p = point(at, y + z, a), q = point(at, y + z, b);
        shell.quad(p, q, q + up * (top - z), p + up * (top - z), color, metal);
      }
      if (kind == GuardMember::Rail) {
        auto p = point(l, y + top, b);
        auto w = (r - l) * u, d = (a - b) * out;
        shell.quad(p, p + w, p + w + d, p + d, iron, metal);
      }
    }, glazed);
    // Anodized jambs, head and shallow sliding track meet the reveal.
    for (double jamb : {x, x + width - .065})
      panel(jamb, y, .065, head, iron, -.095, metal);
    panel(x + .065, y + head - .064, width - .13, .064, iron, -.095, metal);
    panel(x + .065, y, width - .13, .026, iron, -.095, metal);
    const double mid = x + width * .5;
    panel(mid - .04, y, .08, head, iron, -.065, metal);
    panel(mid + .10, y + .83, .046, .63, trim, -.015, metal);
    for (double at : {.86, 1.39}) {
      auto p = point(mid + .12, y + at, -.145), q = p + .13 * out;
      shell.quad(p, q, q + .04 * up, p + .04 * up, trim, metal);
    }
  }
  // Full-height piers span the glazed floor bands. Repeating these strips
  // keeps the cost of upper stories independent of the bay count.
  void bands(const Building &b, double length, double storey, unsigned first,
             unsigned levels, bool ground, bool detailed, bool balconies,
             Id seed, const WindowBand &layout) {
    bool office = b.use == Use::Office;
    auto [masonry, fins, count, pierWidth, sillHeight, lintel, openingShare] =
        layout;
    V accent = glm::mix(b.facade, (seed & 64) ? wood : slate, .58f);
    auto glazing = glassFinish(b, seed);
    for (unsigned k = first; k < levels; ++k) {
      bool shops = ground && !k && (b.use == Use::Shop || office);
      double y = k * storey;
      double sill = shops ? .28 : sillHeight;
      double spandrel = shops ? .85 : lintel;
      if (balconies && (!ground || k)) {
        // Decide the opening before emitting masonry. Both end bays follow
        // their tier's pitch, including the first floor after a setback.
        const bool stagger = (seed & 8) || b.floors >= 7;
        const bool leftDoor = !stagger || (level + k) % 2 == 0;
        const bool rightDoor = !stagger || (level + k) % 2 == 1;
        const double pitch = length / count;
        const double head = storey - spandrel;
        const auto finish = masonry ? brick : cladding;
        panel(0, y + head, length, spandrel, b.facade, 0, finish);
        double last = 0.;
        for (int j = 0; j < count; ++j) {
          const bool patio = (j == 0 && leftDoor) || (j == count - 1 && rightDoor);
          // Curtain-wall buildings keep one recessed ribbon for the adjacent
          // ordinary bays. The patio has its own chart and floor-level cut.
          const int panes = patio || masonry ? 1 :
              count - j - int(rightDoor);
          const double width = patio ? pitch * .76 : pitch * (panes - 1 + openingShare);
          const double x = (j + .5 * panes) * pitch - width * .5;
          const double base = patio ? 0. : sill;
          panel(last, y, x - last, head, b.facade, 0, finish);
          if (patio) {
            if (!shell.capture)
              deck(x, y, width, balconyDepth(b), head, detailed, b.floors >= 7);
          } else {
            panel(x, y, width, sill, b.facade, 0, finish);
            if (detailed)
              relief(x - .08, y + sill - .09, width + .16, .09, accent, .13, stoneFinish);
          }
          auto pane = glazing;
          if (patio)
            pane.y -= patioGlass;
          this->glazing(b, k, unsigned(j), x, y + base, width, head - base,
                        pane, detailed ? .145 : 0., unsigned(panes));
          for (int i = 1; detailed && i < panes; ++i) {
            const double center = x + width * i / panes;
            panel(center - .09, y + sill, .18, head - sill, b.facade, 0, finish);
          }
          j += panes - 1;
          last = x + width;
        }
        panel(last, y, length - last, head, b.facade, 0, finish);
      } else if (masonry && !shops) {
        double pitch = length / count;
        double opening = pitch * openingShare;
        const double height = storey - sill - spandrel;
        const double pier = pitch - opening;
        panel(0, y, length, sill, b.facade, 0, brick);
        panel(0, y + storey - spandrel, length, spandrel, b.facade, 0, brick);
        panel(0, y + sill, .5 * pier, height, b.facade, 0, brick);
        for (int j = 0; j < count; ++j) {
          double x = j * pitch + .5 * pier;
          panel(x + opening, y + sill, j + 1 == count ? .5 * pier : pier,
                height, b.facade, 0, brick);
          this->glazing(b, k, unsigned(j), x, y + sill, opening, height,
                        glazing, detailed ? .145 : 0., 1);
          if (detailed)
            relief(x - .08, y + sill - .09, opening + .16, .09, accent,
                   .13, stoneFinish);
        }
      } else {
        V band = fins && !shops ? accent : b.facade;
        panel(0, y, length, sill, band);
        this->glazing(b, k, 0, 0, y + sill, length, storey - sill - spandrel,
                      glazing, detailed ? .115 : 0., unsigned(count));
        panel(0, y + storey - spandrel, length, spandrel, band);
      }
      if (b.style && b.style->shade > .3 && !balconies && detailed)
        relief(.02, y + storey - spandrel, length - .04, .11, trim,
               .55 * b.style->shade);
    }
    if (balconies)
      return;
    if (b.floors >= 12 && levels > unsigned(ground)) {
      double x = (.435 + .01 * double((seed >> 2) % 3)) * length;
      double width = length - 2 * x;
      double base = ground ? storey : 0.;
      double h = storey * levels - base;
      relief(x, base, width, h, iron, .16, metal);
      if (detailed)
        relief(.5 * length - .06, base, .12, h, trim, .195);
    }
    if (masonry)
      return;
    double width = pierWidth;
    if (detailed) {
      // Mullions and deep reveals break up the glass at pedestrian height.
      for (int j = 0; j < count; ++j) {
        double x = (j + .5) * length / count;
        panel(x - .047, first * storey, .094, (levels - first) * storey,
              iron, -.058, metal);
      }
    }
    for (int j = 0; j <= count; ++j) {
      double x = (length - width) * j / count;
      double height = (levels - first) * storey;
      const bool pier = fins && (j == 0 || j == count || j % 2 == 0);
      V finish = pier ? trim : b.facade;
      if (detailed)
        relief(x, first * storey, width, height, finish, pier ? .36 : .08);
      else
        panel(x, first * storey, width, height, finish, pier ? .24 : .055);
    }
  }
  // Surveyed windows are explicit even at proxy range. A single analytic
  // ribbon cannot encode asymmetric piers, set-backs and the entrance.
  void surveyed(const Building &b, const Envelope &e, double length,
                double storey, unsigned levels, bool detailed, Id seed) {
    const bool near = detailed && !shell.proxy;
    const double depth = e.wallThickness * .5;
    if ((*b.walls)[wall] == WallRole::Gable) {
      panel(0, 0, length, levels * storey, b.facade);
      return;
    }
    if (near && !wall && !level && (b.use == Use::Shop || b.use == Use::Office))
      awning(b, length, storey, streetBays(b, length, true, seed), seed, detailed);
    std::vector<const Opening *> cuts;
    for (unsigned k = 0; k < levels; ++k) {
      const double y = k * storey;
      cuts.clear();
      if (!wall && !level && !k)
        cuts.push_back(&e.entrance);
      auto begin =
          std::ranges::lower_bound(e.windows, level + k, {}, &Opening::floor);
      for (auto it = begin; it != e.windows.end() && it->floor == level + k;
           ++it)
        if (it->wall == wall)
          cuts.push_back(&*it);
      auto start = [&](const Opening *w) {
        return glm::dot(w->corners[0] - origin, u);
      };
      std::ranges::sort(cuts, {}, start);
      double last = 0.;
      for (auto *cut : cuts) {
        const double x = start(cut);
        const auto &pane = cut->corners;
        const double width = glm::distance(pane[0], pane[1]);
        const double sill = pane[0].z - origin.z - y;
        const double head = pane[2].z - origin.z - y;
        assert(x > last && head < storey);
        panel(last, y, x - last, storey, b.facade);
        const bool door = cut == &e.entrance;
        if (!door)
          panel(x, y, width, sill, b.facade);
        panel(x, y + head, width, storey - head, b.facade);
        const auto tag = surveyedGlass(b.use, sill, unsigned((seed >> 17) & 3));
        const auto finish = door ? glm::vec2(0, .65f) : glm::vec2(-1.f, tag);
        // The shader supplies the optical frame for unrecessed proxies.
        if (!near) {
          panel(x, y + (door ? 0. : sill), width, head - (door ? 0. : sill),
                door ? wood : glass, 0, finish);
        } else {
          shell.quad(pane[0], pane[1], pane[2], pane[3], door ? wood : glass,
                     finish);
          recess(pane, door ? glm::dot(origin - pane[0], out) : depth);
          if (door) {
            relief(x - .19, y + head, width + .38, .105, slate, .72);
          } else {
            relief(x - .064, y + sill - .076, width + .128, .076, trim, .09,
                   cladding);
          }
        }
        last = x + width;
      }
      assert(last < length);
      panel(last, y, length - last, storey, b.facade);
      if (near && k + 1 < levels)
        relief(0, y + storey - .15, length, .083, trim, .063, stoneFinish);
    }
  }
  static constexpr double doorWidth = 1.42;
  void bay(double x, double y, double span, double h, bool door, V facade,
           Id seed, bool shop, const Building &building, unsigned k,
           unsigned index) {
    const auto &style = building.style;
    const bool loading = door && building.walls && building.use == Use::Factory;
    double w = door ? (loading ? 2.08 : doorWidth) : span * (shop ? .79 : .52);
    double sill = door ? 0. : shop ? .4 : 1.;
    double head = door ? (loading ? 2.84 : 2.37) : h - .57;
    if (style && !door && !shop) {
      w *= 1. + .16 * style->shade - .28 * style->insulation;
      sill += .18 * style->insulation;
    }
    double margin = (span - w) * .5;
    panel(x, y, margin, h, facade);
    panel(x + span - margin, y, margin, h, facade);
    x += margin;
    if (!door)
      panel(x, y, w, sill, facade);
    panel(x, y + head, w, h - head, facade);
    // The glazing sits behind the wall plane, bounded by reveals.
    auto a = point(x, y + sill), b = a + u * w, c = point(x + w, y + head),
         d = c - u * w;
    D t = out * (style ? .15 + .12 * style->insulation : .15);
    opening(building, k, index, {a - t, b - t, c - t, d - t}, door);
    auto framed = glassFinish(building, seed);
    framed.y -= modeledFrame;
    shell.quad(a - t, b - t, c - t, d - t, door ? wood : glass,
               door ? glm::vec2(0, .65f) : framed);
    recess({a - t, b - t, c - t, d - t}, glm::length(t));
    relief(x - .09, y + head, w + .18, .095, door ? slate : trim,
           door ? .72 : .09 + (style ? .55 * style->shade : 0.));
    if (!door) {
      panel(x + w * .5 - .034, y + sill, .068, head - sill, iron, -.10, metal);
      panel(x, y + head - .35, w, .045, iron, -.092, metal);
      relief(x - .08, y + sill - .09, w + .16, .09, trim, .12, stoneFinish);
    } else {
      panel(x + .17, y + 1.1, w - .34, .92, glass, -.12,
            framed);
      for (int j = 0; j < 4; ++j)
        relief(x - .3, y - (j + 1) * .16, w + .6, .16, stone, .36 * (j + 1),
               stoneFinish);
    }
  }
  static int streetBays(const Building &b, double length, bool front, Id seed) {
    bool retail = b.use == Use::Shop || b.use == Use::Office;
    bool row = b.roof == Roof::Flat && b.floors < 5;
    double bayWidth = retail ? 3.6
                      : row  ? 2.5 + .31 * double((seed >> 6) % 5)
                             : 3.2;
    if (b.style)
      bayWidth *= 1. + .28 * b.style->insulation - .12 * b.style->shade;
    int count = std::max(1, int(length / bayWidth));
    if (front && count % 2 == 0)
      ++count;
    return count;
  }
  void awning(const Building &b, double length, double storey, int count, Id seed, bool detailed) {
    constexpr V canvas[] = {{.59, .09, .04},
                            {.06, .28, .27},
                            {.76, .45, .16},
                            slate,
                            {.15, .23, .32}};
    V canopy = b.use == Use::Office
                   ? slate
                   : canvas[(seed >> 12) % std::size(canvas)];
    int bays = b.use == Use::Shop && (seed & 64) ? count : 1;
    double pitch = length / bays;
    for (int j = 0; j < bays; ++j) {
      double depth = (bays == 1 || j == bays / 2) ? 1.07 : .62;
      if (b.use == Use::Shop && (seed & 128)) {
        // A pitched shop awning, with folded valance and side cheeks.
        double eave = storey - .85;
        auto a = point(j * pitch + .12, eave, depth);
        auto uSpan = (pitch - .24) * u;
        auto c = point(j * pitch + .12, eave + .60);
        shell.quad(a, a + uSpan, c + uSpan, c, canopy);
        shell.face(a, c, c - .60 * up, canopy);
        shell.face(a + uSpan, c + uSpan - .60 * up, c + uSpan, canopy);
        panel(j * pitch + .12, eave - .17, pitch - .24, .17, canopy, depth);
        if (detailed) {
          int stripes = std::max(1, int(pitch / .72));
          for (int k = 0; k < stripes; ++k) {
            auto offset = uSpan * ((k + .25) / stripes) + .012 * up;
            auto strip = uSpan * (.32 / stripes);
            shell.quad(a + offset, a + offset + strip, c + offset + strip,
                       c + offset, trim);
          }
        }
      } else {
        relief(j * pitch + .12, storey - .72, pitch - .24, .39, canopy,
               depth);
        if (detailed)
          panel(j * pitch + .12, storey - .72, pitch - .24, .082, trim,
                depth + .018);
      }
    }
  }
  // At street level, shopfront widths follow the actual frontage,
  // preserving a central entrance even with split awnings.
  void facade(const Building &b, double length, double storey, unsigned levels,
              unsigned side, bool ground, bool detailed, Id seed) {
    bool front = side == 0;
    bool balcony = b.use == Use::Apartment &&
                   (front || (side == 2 && (seed & 16)) || out.y < -.7);
    if (b.style)
      balcony =
          balcony && double(derive(b.designKey(), 965, side) >> 11) * 0x1p-53 <
                         b.style->balcony;
    bool retail = b.use == Use::Shop || b.use == Use::Office;
    int count = streetBays(b, length, front, seed);
    auto layout = windowBand(b, length, out.y, seed);
    if (shell.proxy) {
      // One quad per facade tier. Match the exact bays and floor pitch
      // of the full envelope. A negative second channel selects glazing.
      auto &m = shell.m;
      unsigned first = m.vertices.size();
      double plinth = ground ? b.foundation : 0.;
      auto material = layout.proxy(storey, glassFinish(b, seed), balcony, seed & 8 || b.floors >= 7);
      for (auto xy :
           {Point{0, -plinth}, Point{length, -plinth},
            Point{length, storey * levels}, Point{0, storey * levels}}) {
        auto pos = origin + u * xy.x + up * xy.y;
        m.vertices.push_back({V(pos),
                              V(out),
                              b.facade,
                              material,
                              {float(xy.x * layout.count / length),
                               float(level + xy.y / storey)},
                              {V(u), 1}});
      }
      m.indices.insert(m.indices.end(), {first, first + 1, first + 2, first,
                                         first + 2, first + 3});
      return;
    }
    double span = length / count;
    if (ground && detailed) {
      // Align the plinth returns with the jambs of the central entry.
      if (front) {
        const double run = (length - doorWidth) * .5;
        relief(0, 0, run, .29, stone, .045, stoneFinish);
        relief(length - run, 0, run, .29, stone, .045, stoneFinish);
      } else {
        relief(0, 0, length, .29, stone, .045, stoneFinish);
      }
    }
    if (front && retail && ground)
      awning(b, length, storey, count, seed, detailed);
    unsigned closeFloors =
        detailed && ground ? (b.floors >= 5 || balcony || retail ? 1 : levels)
                           : 0;
    if (levels > closeFloors) {
      if (b.floors > 1)
        bands(b, length, storey, closeFloors, levels, ground, detailed, balcony,
              seed, layout);
      else
        panel(0, 0, length, storey, b.facade);
    }
    for (unsigned k = 0; k < closeFloors; ++k) {
      for (int j = 0; j < count; ++j)
        bay(span * j, k * storey, span, storey, front && !k && j == count / 2,
            b.facade, seed, retail && !k, b, k, unsigned(j));
      relief(0, (k + 1) * storey - .23, length, .12,
             k + 1 == b.floors ? slate : trim, .115);
    }
  }
};
// Every output traverses the same profile. A capture skips mesh allocation.
void emit(const Building &b,bool detailed,Envelope *capture,Mesh &mesh,bool proxy=false,bool cap=false,
          const std::optional<CityStyle> &city={}) {
  if (b.footprint.size() != 4 || !b.floors ||
      !(b.height > 0 && b.foundation > 0))
    throw std::invalid_argument("invalid building envelope");
  Shell shell{mesh,capture,proxy};
  // The capture pass lays out storeys and the entrance without emitting
  // glass. The mesh pass below consumes the finished survey schedule.
  std::optional<Envelope> survey;
  if (b.walls && !capture && !cap) survey=envelope(b,{});
  std::array<D, 4> p;
  for (unsigned i = 0; i < 4; ++i)
    p[i] = D(b.footprint[i], b.base);
  auto width = glm::distance(p[0], p[1]);
  auto depth = glm::distance(p[1], p[2]);
  auto roofHeight = rise(b.roof, width, b.floors, b.style);
  if (b.roof == Roof::Flat && b.height - roofHeight < 3. * b.floors)
    roofHeight = 0;
  const double h = b.height - roofHeight, storey = h / b.floors;
  if (!(width >= (b.walls ? 3. : 5.) - 1.e-6 && depth >= 5. - 1.e-6 && storey >= 3.))
    throw std::invalid_argument("invalid building dimensions");
  BuildingProfile profile(b.designKey(), b.floors, b.roof, b.use, width, depth,
                          p[3].y > p[0].y, b.style ? b.style->courtyard : 0.);
  constexpr V membranes[] = {{.36, .35, .32},
                             {.48, .44, .38},
                             {.23, .29, .3},
                             {.54, .56, .53},
                             {.28, .33, .28}};
  V covering = membranes[(profile.seed >> 11) % std::size(membranes)];
  const bool court = profile.court;
  constexpr double wing = BuildingProfile::wing;
  unsigned start = 0;
  for (unsigned part = 0; start < b.floors; ++part) {
    unsigned end = profile.endFloor(part);
    if (capture) {
      double dx = capture->wallThickness / glm::distance(p[0], p[1]);
      double dy = capture->wallThickness / glm::distance(p[0], p[3]);
      auto inside = inset(p, dx, dx, dy, dy);
      for (unsigned k = start; k < end; ++k) {
        double z = b.base + k * storey;
        auto &floor = capture->floors.emplace_back();
        floor.id = derive(b.id, 960, k);
        floor.base = z;
        floor.ceiling = z + storey - .20;
        floor.boundary.assign(p.begin(), p.end());
        floor.inside.assign(inside.begin(), inside.end());
        if (court) {
          auto voidWithWalls =
              b.walls ? inset(p, wing, wing, wing, wing)
                      : inset(p, wing - dx, wing - dx, wing - dy, wing - dy);
          floor.courtyard.assign(voidWithWalls.rbegin(), voidWithWalls.rend());
        }
      }
    }
    for (unsigned i = 0; i < 4; ++i) {
      auto edge = p[(i + 1) % 4] - p[i];
      auto u = glm::normalize(edge);
      Wall wall{shell, p[i], u, glm::cross(u, up), start, i};
      if (!part && (!proxy || survey))
        wall.panel(0, -b.foundation, glm::length(edge), b.foundation, stone, 0,
                   cap ? glm::vec2(0, .65f) : stoneFinish);
      if (!proxy && !cap && detailed && b.roof == Roof::Flat && b.floors > 1) {
        const double top = storey * (end - start);
        wall.relief(0, top - .105, glm::length(edge), .105, slate, .15, metal);
      }
      if (cap) continue;
      if (survey) {
        wall.surveyed(b,*survey,glm::length(edge),storey,end-start,detailed,profile.seed);
      } else if (b.walls) {
        if (!i && !part) {
          // Preserve the original door ID and exact local frame. Saved
          // thermal volumes depend on bit-identical partition coordinates.
          double length = glm::length(edge);
          int count = Wall::streetBays(b, length, true, profile.seed);
          double span = length / count;
          wall.bay(span * (count / 2), 0, span, storey, true, b.facade,
                   profile.seed, false, b, 0, unsigned(count / 2));
        }
      } else {
        wall.facade(b, glm::length(edge), storey, end - start, i, !part, detailed,
                    profile.seed);
      }
    }
    for (auto &q : p)
      q += up * (storey * (end - start));
    if (end < b.floors) {
      auto [left, right, front, rear] = profile.setback(part);
      auto upper = inset(p, left, right, front, rear);
      if(proxy) shell.quad(p[0],p[1],p[2],p[3],covering);
      else terrace(shell, p, upper, covering);
      p = upper;
    }
    start = end;
  }
  constexpr V tiles[] = {
      {.55, .17, .09}, {.26, .115, .08}, slate, {.17, .26, .34}};
  V roofColor =
      b.use == Use::Factory ? tiles[3] : tiles[profile.seed % std::size(tiles)];
  if (b.roof == Roof::Flat) {
    auto edge = proxy?p:inset(p, .031, .031, .031, .031);
    if(!proxy)terrace(shell, p, edge, trim);
    if (court) {
      auto rim = inset(p, wing, wing, wing, wing);
      terrace(shell, edge, rim, covering);
      Deck ground = rim;
      for (auto &q : ground)
        q.z = b.base;
      // The occupied building renders its own open galleries and court floor.
      if (!cap || !b.walls) {
        terrace(shell, rim, ground, b.facade);
        shell.quad(ground[0], ground[1], ground[2], ground[3], stone);
      }
    } else {
      shell.quad(edge[0], edge[1], edge[2], edge[3], covering);
    }
    if (roofHeight > 0 && (!proxy || detailed)) {
      const auto support = court ? inset(p, .03, .69, .08, .08) : p;
      if (city) {
        // The survey owns gross height and terrace boundaries. Keep the
        // mechanical storey entirely inside its existing allowance.
        const auto rim = inset(p,.018,.018,.018,.018);
        const double parapet = roofHeight * (.19 + .07 * city->crown);
        auto raised = p, coping = rim;
        for (unsigned i=0; i<4; ++i) {
          raised[i] += parapet*up;
          coping[i] += parapet*up;
        }
        for (unsigned i=0; i<4; ++i) {
          const auto j = (i+1)%4;
          shell.quad(p[i],p[j],raised[j],raised[i],b.facade,cladding);
          shell.quad(rim[j],rim[i],coping[i],coping[j],stone,stoneFinish);
          shell.quad(raised[i],raised[j],coping[j],coping[i],iron,metal);
        }
        const auto core = inset(support, .02, .39, .02, .02);
        equipment(shell, core, roofHeight, city->key, b.facade);
        const unsigned units = 1 + city->crown;
        for (unsigned i = 0; i < units; ++i) {
          const double a = .1 + .8*i/units, d =  .53/units;
          auto bank = inset(support,.67,.12,a,1.-a-d);
          const auto lift = roofHeight * .41 * up;
          for (unsigned k=0; k<4; ++k) {
            const auto j = (k+1)%4;
            shell.quad(bank[k],bank[j],bank[j]+lift,bank[k]+lift,slate,metal);
          }
          for (auto &v:bank) v+=lift;
          shell.quad(bank[0],bank[1],bank[2],bank[3],stone,stoneFinish);
          for (unsigned k=0; k<4; ++k) {
            auto fin = inset(bank,.08,.08,.10+.20*k,.82-.20*k);
            const auto lip = .04*up;
            shell.quad(fin[0],fin[1],fin[1]+lip,fin[0]+lip,iron,metal);
            shell.quad(fin[3]+lip,fin[2]+lip,fin[2],fin[3],iron,metal);
            shell.quad(fin[0]+lip,fin[1]+lip,fin[2]+lip,fin[3]+lip,iron,metal);
          }
        }
      } else {
        equipment(shell, support, roofHeight, profile.seed, b.facade);
      }
    }
  } else {
    D axis = glm::normalize(p[3] - p[0]);
    double hip = b.roof == Roof::Hip ? std::min(depth * .32, width * .36) : 0.;
    D a = (p[0] + p[1]) * .5 + up * roofHeight + axis * hip;
    D b2 = (p[2] + p[3]) * .5 + up * roofHeight - axis * hip;
    shell.quad(p[1], p[2], b2, a, roofColor);
    shell.quad(p[3], p[0], a, b2, roofColor);
    shell.face(p[0], p[1], a, hip ? roofColor : b.facade);
    shell.face(p[2], p[3], b2, hip ? roofColor : b.facade);
  }
}
} // namespace

Mesh buildingMesh(const Building &b, bool detailed) {
  Mesh mesh;
  emit(b,detailed,nullptr,mesh);
  mesh.finalize();
  return mesh;
}
namespace {
CityStyle finishSchedule(const Building &b, Id place) {
  constexpr Program uses[]{Program::house, Program::apartment, Program::shop,
                           Program::office, Program::factory, Program::civic};
  return cityStyle(place,b.id,uses[unsigned(b.use)]);
}

void finishSurvey(Mesh &mesh, const Building &b, const CityStyle &style) {
  const V vertical(0,0,1);
  const V origin(b.footprint.front(),b.base);
  constexpr V glaze[]{{.28f,.63f,1.42f},{1.f,.90f,.73f},{.52f,.68f,.83f},{.74f,.46f,.32f}};
  const V eave(glm::normalize(b.footprint[1]-b.footprint.front()),0);
  for (auto &v:mesh.vertices) {
    const auto surface = v.metalRough;
    // Glazing and projected porch lights carry their own BRDF and UVs.
    if (surface.y<0 || surface.x<0) continue;
    const V relative = v.position-origin;
    unsigned slot = style.wall;
    if (surface == metal) slot=9;
    else if (surface == stoneFinish) slot=style.podium;
    else if (surface == brick) slot=3+(style.key&1);
    else if (surface.y==.65f && v.normal.z>.25f) slot=b.roof==Roof::Flat ? 10u : 11u;
    else if (surface.y==.65f && v.albedo==wood) slot=8;
    else if (surface.y==.65f && v.albedo==stone) slot=style.podium;
    // Use a single metre origin for every reveal and pier, independent of
    // triangle splitting. The chart follows the eave on a horizontal cap.
    const auto tangent = std::abs(v.normal.z)>.999f ?
        glm::normalize(eave-v.normal*glm::dot(v.normal,eave)) :
        glm::normalize(glm::cross(vertical,v.normal));
    v.tangent={tangent,1};
    v.uv={glm::dot(relative,tangent),glm::dot(relative,glm::cross(v.normal,tangent))};
    v.metalRough={std::max(0.f,relative.z),float(33+slot)};
    v.albedo=slot==9 ? glm::mix(V(.61f),V(.93f),v.albedo) : style.tint;
    if (slot==11) v.albedo*=glaze[(style.key>>19)%4];
  }
}
}

Mesh buildingMesh(const Building &b, bool detailed, Id place) {
  Mesh mesh;
  const auto style=finishSchedule(b,place);
  emit(b,detailed,nullptr,mesh,false,false,style);
  finishSurvey(mesh,b,style);
  mesh.finalize();
  return mesh;
}

void finishBuildingMesh(Mesh &mesh, const Building &b, Id place) {
  finishSurvey(mesh,b,finishSchedule(b,place));
}

Mesh buildingCover(const Building &b, std::optional<Id> place) {
  Mesh mesh;
  emit(b,true,nullptr,mesh,false,true,place ? std::optional{finishSchedule(b,*place)} : std::nullopt);
  mesh.finalize();
  return mesh;
}
void appendBuildingProxy(Mesh &mesh,const Building &b,bool roofEquipment){
  emit(b,roofEquipment,nullptr,mesh,true);
}

Envelope envelope(const Building &b, const Utilities &utilities) {
  Envelope out;
  out.building = b.id;
  out.planetary = b.walls.has_value();
  out.parcel = b.parcel;
  out.use = b.use;
  out.footprint = b.footprint;
  out.orientation = b.orientation;
  out.height = b.height;
  out.foundation = b.foundation;
  out.finish = b.facade;
  out.roof = b.roof;
  const auto style = b.style.value_or(Architecture{});
  out.structure = b.use == Use::Factory ? StructureType::Steel
                  : b.floors >= 5 || b.use == Use::Office
                      ? StructureType::ReinforcedConcrete
                  : b.floors <= 2 && style.timber > .5 ? StructureType::Timber
                                                       : StructureType::Masonry;
  out.cladding = style.coastal > .55      ? Cladding::WeatherproofPanel
                 : style.insulation > .55 ? Cladding::InsulatedPanel
                 : out.structure == StructureType::Timber ? Cladding::Boards
                                                          : Cladding::Render;
  out.wallThickness = .21 + .15 * style.insulation + .04 * style.coastal;
  Mesh unused;
  emit(b,true,&out,unused);
  if (b.walls) layOutWindows(out,b);
  for (const auto &net : utilities.networks)
    for (const auto &node : net.nodes)
      if (node.building && node.building == b.id)
        out.services.at(unsigned(net.kind)) = node;
  return out;
}
} // namespace omg::city
