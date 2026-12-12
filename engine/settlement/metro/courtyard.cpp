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
struct Clearance {
  const Quad &q;
  Quad normals;
  explicit Clearance(const Quad &outline) : q(outline) {
    for (unsigned j = 0; j < 4; ++j)
      normals[j] = left(glm::normalize(q[(j + 1) % 4] - q[j]));
  }
  double operator()(Point p) const {
    double distance = 1.e9;
    for (unsigned j = 0; j < 4; ++j)
      distance = std::min(distance, glm::dot(p - q[j], normals[j]));
    return distance;
  }
};

// In a long, sheared plot the frontage and rear may have no common
// projection. Fit an orthogonal work area in a chosen direction, bounded
// by the more restrictive endpoint of each of the four straight edges.
struct WorkArea {
  Point origin, x, y;
  double width, depth;
  bool usable() const { return width > 6. && depth > 4.; }
  Point at(double u, double v) const { return origin + u * x + v * y; }
};
WorkArea fit(const Quad &q, Point y) {
  Point x = -left(y);
  auto u = [&](unsigned i) { return glm::dot(q[i] - q[0], x); };
  auto v = [&](unsigned i) { return glm::dot(q[i] - q[0], y); };
  double lo = std::max(0., u(3)), hi = std::min(u(1), u(2));
  double front = std::max(0., v(1)), rear = std::min(v(2), v(3));
  return {q[0] + x * lo + y * front, x, y, hi - lo, rear - front};
}
void plant(Courtyard &out, bool right) {
  auto &q = out.boundary;
  double width = glm::distance(q[0], q[1]), depth = glm::distance(q[0], q[3]);
  double demand = 1. + width * depth * (.0009 + .002 * out.shade);
  auto limit = unsigned(std::min(6., demand + roll(out.id, 5)));
  Clearance boundary(q), activity(out.activity), drive(out.approach),
      path(*out.path);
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
    double room = std::min(
        {boundary(center), -activity(center), -drive(center), -path(center)});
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
  double clearance = std::max(clear0, clear1);
  if (!(std::min(h0, h1) - back - .6 > 4. && clearance >= 1.95))
    return {};
  auto pos = [&](double u, double v) { return q[0] + x * u + y * v; };
  auto l = [&](double v) { return pos(v * dx0 + .32 * scale0, v); };
  auto r = [&](double v) { return pos(span + v * dx1 - .32 * scale1, v); };

  Courtyard out;
  out.id = derive(lot.id, 3180);
  out.boundary = {l(back), r(back), r(h1 - .6), l(h0 - .6)};
  Clearance inside(q);
  if (inside(out.boundary[2]) < 0. || inside(out.boundary[3]) < 0.)
    return {};
  bool right = clear1 > clear0;
  Point along = glm::normalize(right ? z : a);
  auto area = fit(out.boundary, y);
  bool turned = false;
  if (area.depth > span || !area.usable()) {
    auto sideArea = fit(out.boundary, along);
    if (sideArea.usable() &&
        (!area.usable() ||
         sideArea.width * sideArea.depth > area.width * area.depth)) {
      area = sideArea;
      turned = true;
    }
  }
  if (!area.usable())
    return {};
  double width = area.width, depth = area.depth;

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

  double gate = lane * (right ? scale1 : scale0);
  if (gate + .32 * (scale0 + scale1) > span)
    return {};
  Point strip = x * gate;
  out.approach = right ? Quad{r(0.) - strip, r(0.), r(back), r(back) - strip}
                       : Quad{l(0.), l(0.) + strip, l(back) + strip, l(back)};
  auto rect = [&](double u, double v, double w, double h) {
    auto a0 = area.at(u, v);
    Point du = area.x * w, dv = area.y * h;
    return Quad{a0, a0 + du, a0 + du + dv, a0 + dv};
  };
  if (out.use == Parking || out.use == Service) {
    double pitch = factory ? 3.6 : 2.6, length = factory ? 8. : 5.2;
    // Leave the full turning aisle in front. A parking tree is confined to
    // an island next to the stalls, on the side opposite the entry.
    out.bays = std::min(14u, unsigned((width - 4.) / pitch));
    double w = pitch * out.bays, v = depth - length - .6;
    double u = (width - w) * .5;
    if (!factory) {
      u += right ? 1.55 : -1.55;
      double center = right ? u - 1.75 : u + w + 1.75;
      out.trees[out.treeCount++] = {area.at(center, v + length * .5), 1.5};
    }
    out.activity = rect(u, v, w, length);
  } else {
    // Vary the distance and offset of the occupied pad. Its complete
    // rectangle fits in the common interval of both oblique boundaries.
    double w = std::min(19., width * (.31 + .35 * roll(out.id, 6)));
    double d = std::clamp(depth * (.28 + .24 * roll(out.id, 7)), 1.65, 21.);
    if (out.use == KitchenGarden) {
      // Either edge can be the entrance. Allow a 1.4 m aisle and a
      // one-metre planting strip on each side even on a short plot.
      w = std::max(w, 3.4);
      d = std::max(d, 3.4);
    } else if (out.use == Badminton) {
      w = 15.4;
      d = 8.1;
    }
    double u = (width - w) * (.18 + .64 * roll(out.id, 8));
    double v = (depth - d) * (.34 + .38 * roll(out.id, 9));
    auto end = area.at(u + w * .5, v);
    auto start = (out.approach[2] + out.approach[3]) * .5;
    // A diagonal connector narrows in projection. Shallow and side-facing
    // pads take a right-angle path with an unbroken 1.4 m passage.
    if (!turned && std::abs(glm::dot(end - start, x)) <= .9 * v) {
      out.path =
          Quad{out.approach[3], out.approach[2], end + x * .7, end - x * .7};
    } else {
      // Intersect the approach with the two edges of the cross path.
      // The gate stays on the street even when the pad follows the side.
      double scale = glm::dot(along, area.y);
      double gap = lane / scale + .35;
      if (width < w + gap)
        return {};
      auto edge = out.boundary[right ? 1 : 0];
      auto outer = [&](double t) {
        return edge + along * (glm::dot(area.at(0., t) - edge, area.y) / scale);
      };
      auto inner = [&](double t) {
        return outer(t) + area.x * ((right ? -lane : lane) / scale);
      };
      auto z0 = v + (d - lane) * .5, z1 = z0 + lane;
      if (right) {
        u = std::min(u, width - gap - w);
        out.approach[2] = outer(z1);
        out.approach[3] = inner(z1);
        out.path =
            Quad{inner(z0), inner(z1), area.at(u + w, z1), area.at(u + w, z0)};
      } else {
        u = std::max(u, gap);
        out.approach[2] = inner(z1);
        out.approach[3] = outer(z1);
        out.path = Quad{inner(z1), inner(z0), area.at(u, z0), area.at(u, z1)};
      }
    }
    out.activity = rect(u, v, w, d);
  }
  // The cross path can climb across a slope even when the side lane
  // follows a contour. Check the actual grade on both legs.
  auto accessible = [&](const Quad &route) {
    auto from = (route[0] + route[1]) * .5;
    auto to = (route[2] + route[3]) * .5;
    double rise = std::abs(ground(c, to) - ground(c, from));
    return rise <= glm::distance(from, to) * (out.bays ? .05 : .08);
  };
  if (!accessible(out.approach) || (out.path && !accessible(*out.path)))
    return {};
  if (out.path)
    plant(out, right);
  return out;
}
} // namespace omg::city::metro
