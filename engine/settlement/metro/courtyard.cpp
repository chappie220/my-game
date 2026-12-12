#include "engine/settlement/metro/courtyard.hpp"
#include <algorithm>
#include <cmath>

namespace omg::city::metro {
namespace {
using enum YardUse;
double unit(double x) { return std::clamp(x, 0., 1.); }
double roll(Id id, unsigned k) {
  return double(derive(id, 3181, k) >> 11) * 0x1p-53;
}
Point left(Point axis) { return {-axis.y, axis.x}; }

// A signed half-plane test also bounds the complete tree crown, including
// across a skewed rear boundary or the diagonal path to the terrace.
double inside(const Quad &q, Point p) {
  double distance = 1.e9;
  for (unsigned j = 0; j < 4; ++j) {
    auto n = left(glm::normalize(q[(j + 1) % 4] - q[j]));
    distance = std::min(distance, glm::dot(p - q[j], n));
  }
  return distance;
}
void plant(Courtyard &out, bool right) {
  auto &q = out.boundary;
  double width = glm::distance(q[0], q[1]), depth = glm::distance(q[0], q[3]);
  double demand = 1. + width * depth * (.0009 + .002 * out.shade);
  auto limit = unsigned(std::min(6., demand + roll(out.id, 5)));
  // Distribute candidates over the garden margins. Do not block the drive,
  // plant into a sports surface or overhang an adjacent parcel.
  for (unsigned i = 0; i < 12 && out.treeCount < limit; ++i) {
    double u = .11 + .12 * roll(out.id, 10 + i);
    double v = .19 + .66 * roll(out.id, 30 + i);
    if (i % 3 == 1)
      u = 1. - u;
    if (i % 3 == 2) {
      u = .28 + .44 * roll(out.id, 50 + i);
      v = .81 + .1 * roll(out.id, 70 + i);
    }
    if (!right)
      u = 1. - u;
    Point center =
        glm::mix(glm::mix(q[0], q[1], u), glm::mix(q[3], q[2], u), v);
    double room = std::min(inside(q, center), -inside(out.activity, center));
    room = std::min(
        {room, -inside(out.approach, center), -inside(*out.path, center)});
    for (unsigned k = 0; k < out.treeCount; ++k)
      room = std::min(room, glm::distance(out.trees[k].center, center) -
                                out.trees[k].radius);
    double radius = std::min(room - .2, 1.65 + 1.6 * out.shade +
                                            1.25 * roll(out.id, 90 + i));
    if (radius > 1.3)
      out.trees[out.treeCount++] = {center, radius};
  }
}
} // namespace

std::optional<Courtyard> courtyard(const Plan &p, const Lot &lot) {
  auto &b = p.blocks.at(lot.block);
  auto &c = p.cells.at(b.cell);
  auto &s = p.streets.at(lot.street);
  auto &building = lot.building;
  if (b.space != Space::None || !c.built() || c.terrain != GroundType::Land ||
      !(c.slope <= .08) || s.crossing != Crossing::Surface ||
      s.kind < StreetClass::Primary || s.kind == StreetClass::Ramp ||
      building.footprint.empty())
    return {};
  auto &q = lot.boundary;
  Point x = glm::normalize(q[1] - q[0]), y = left(x);
  double span = glm::distance(q[0], q[1]);
  auto a = q[3] - q[0], z = q[2] - q[1];
  double h0 = glm::dot(a, y), h1 = glm::dot(z, y);
  if (!(span > 6. && h0 > 5. && h1 > 5.))
    return {};
  double dx0 = glm::dot(a, x) / h0, dx1 = glm::dot(z, x) / h1;
  double scale0 = std::hypot(1., dx0), scale1 = std::hypot(1., dx1);
  double back = 0., clear0 = span, clear1 = span;
  // Reserve the entire footprint, the loading bay and the existing arrival
  // ribbon. Minimum clearance to a straight side occurs at a polygon vertex.
  auto reserve = [&](Point pt) {
    double u = glm::dot(pt - q[0], x), v = glm::dot(pt - q[0], y);
    back = std::max(back, v);
    clear0 = std::min(clear0, (u - v * dx0) / scale0);
    clear1 = std::min(clear1, (span + v * dx1 - u) / scale1);
  };
  for (auto pt : building.footprint)
    reserve(pt);
  for (auto pt : building.serviceBay)
    reserve(pt);
  bool factory = building.use == Use::Factory;
  if (!(glm::distance(building.entrance, lot.access) > .1))
    return {};
  auto heading = glm::normalize(building.entrance - lot.access);
  auto side = left(heading) * (factory ? 2.9 : 1.31);
  for (auto pt : {lot.access, building.entrance + heading * .08}) {
    reserve(pt + side);
    reserve(pt - side);
  }
  back += .85;
  double depth = std::min(h0, h1) - back - .6;
  double lo = std::max(back * dx0, (h0 - .6) * dx0) + .32 * scale0;
  double hi = span + std::min(back * dx1, (h1 - .6) * dx1) - .32 * scale1;
  double width = hi - lo, clearance = std::max(clear0, clear1);
  if (!(depth > 4. && width > 6. && clearance >= 1.95))
    return {};
  auto pos = [&](double u, double v) { return q[0] + x * u + y * v; };
  auto l = [&](double v) { return pos(v * dx0 + .32 * scale0, v); };
  auto r = [&](double v) { return pos(span + v * dx1 - .32 * scale1, v); };

  Courtyard out;
  out.id = derive(lot.id, 3180);
  out.boundary = {l(back), r(back), r(h1 - .6), l(h0 - .6)};
  if (inside(q, out.boundary[2]) < 0. || inside(q, out.boundary[3]) < 0.)
    return {};
  auto &f = p.fabric.at(c.fabric);
  auto &weather = p.region.features;
  double heat = unit((weather.temperature - 279.) / 22.);
  out.shade = unit(.45 * f.architecture.shade + .32 * heat +
                   .23 * f.architecture.courtyard);
  out.greenness = unit(.39 * weather.moisture + .26 * c.soil + .23 * out.shade +
                       .15 * f.fringe + .09 * f.low + .1 * roll(out.id, 0));
  out.heritage = unit(.68 * f.historic + .22 * f.architecture.timber +
                      .1 * f.architecture.courtyard);

  bool work = building.use == Use::Office || building.use == Use::Shop;
  bool home = building.use == Use::House;
  double parking = (work   ? .66
                    : home ? .03
                           : .25) -
                   .16 * b.density - .19 * c.transit - .22 * f.historic +
                   .08 * f.retail;
  // Shared play courts are occasional amenities, with a stronger demand
  // from schools than from ordinary residential compounds.
  bool school = building.use == Use::Civic && c.district != none &&
                p.districts.at(c.district).role == Function::Education;
  double leisure = (school                       ? .32
                    : building.use == Use::Civic ? .08
                                                 : .022) +
                   .038 * b.density - .035 * f.historic;
  bool right = clear1 > clear0;
  double lane = 1.4;
  bool drive = (s.kind >= StreetClass::Collector || (factory && s.freight)) &&
               !s.railReserve && c.slope <= .05;
  if (factory && drive && clearance >= 4.8 && depth >= 17. && width >= 12.) {
    out.use = Service;
    lane = 4.2;
  } else if (!factory && drive && clearance >= 4. && depth >= 12. &&
             width >= 10. && roll(out.id, 1) < parking) {
    out.use = Parking;
    lane = 3.4;
  } else if (home && roll(out.id, 2) < .39 + .37 * f.fringe + .23 * c.soil)
    out.use = KitchenGarden;
  else if (!work && !home && !factory && depth > 11. && width > 18. &&
           c.slope <= .035 && roll(out.id, 3) < leisure)
    out.use = Badminton;
  else if (factory || work ||
           roll(out.id, 4) < .18 * b.density + .42 * out.heritage)
    out.use = Terrace;
  else
    out.use = ShadeCourt;

  Point strip = x * (lane * (right ? scale1 : scale0));
  out.approach = right ? Quad{r(0.) - strip, r(0.), r(back), r(back) - strip}
                       : Quad{l(0.), l(0.) + strip, l(back) + strip, l(back)};
  auto rect = [&](double u, double v, double w, double h) {
    auto a0 = pos(u, v);
    return Quad{a0, a0 + x * w, a0 + x * w + y * h, a0 + y * h};
  };
  if (out.use == Parking || out.use == Service) {
    double pitch = factory ? 3.6 : 2.6, length = factory ? 8. : 5.2;
    // Leave the full turning aisle in front. A parking tree is confined to
    // an island next to the stalls, on the side opposite the entry.
    out.bays = std::min(14u, unsigned((width - 4.) / pitch));
    double w = pitch * out.bays, v = back + depth - length - .6;
    double u = (lo + hi - w) * .5;
    if (!factory) {
      u += right ? 1.55 : -1.55;
      double center = right ? u - 1.75 : u + w + 1.75;
      out.trees[out.treeCount++] = {pos(center, v + length * .5), 1.5};
    }
    out.activity = rect(u, v, w, length);
  } else {
    // Vary the distance and offset of the occupied pad. Its complete
    // rectangle fits in the common interval of both oblique boundaries.
    double w = std::min(19., width * (.31 + .35 * roll(out.id, 6)));
    double d = std::clamp(depth * (.28 + .24 * roll(out.id, 7)), 1.65, 21.);
    if (out.use == Badminton) {
      w = 15.4;
      d = 8.1;
    }
    double u = lo + (width - w) * (.18 + .64 * roll(out.id, 8));
    double v = back + (depth - d) * (.34 + .38 * roll(out.id, 9));
    auto end = pos(u + w * .5, v);
    auto start = (out.approach[2] + out.approach[3]) * .5;
    // A diagonal connector narrows in projection. On shallow lots use an
    // elbow along the side instead, with an unbroken 1.4 m passage.
    if (std::abs(glm::dot(end - start, x)) <= .9 * (v - back)) {
      out.path =
          Quad{out.approach[3], out.approach[2], end + x * .7, end - x * .7};
    } else {
      auto gap = glm::length(strip) + .35;
      if (width < w + gap)
        return {};
      auto z0 = v + (d - lane) * .5, z1 = z0 + lane;
      if (right) {
        u = std::min(u, hi - gap - w);
        out.approach[2] = r(z1);
        out.approach[3] = r(z1) - strip;
        out.path =
            Quad{r(z0) - strip, r(z1) - strip, pos(u + w, z1), pos(u + w, z0)};
      } else {
        u = std::max(u, lo + gap);
        out.approach[2] = l(z1) + strip;
        out.approach[3] = l(z1);
        out.path = Quad{l(z1) + strip, l(z0) + strip, pos(u, z0), pos(u, z1)};
      }
    }
    out.activity = rect(u, v, w, d);
    plant(out, right);
  }
  auto from = (out.approach[0] + out.approach[1]) * .5;
  auto to = (out.approach[2] + out.approach[3]) * .5;
  double rise = std::abs(ground(c, to) - ground(c, from));
  if (!(rise <= glm::distance(from, to) * (out.bays ? .05 : .08)))
    return {};
  return out;
}
} // namespace omg::city::metro
