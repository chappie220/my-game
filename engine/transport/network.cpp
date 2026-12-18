#include "engine/transport/network.hpp"
#include "engine/architecture/power_site.hpp"
#include "engine/transport/railway.hpp"
#include <numbers>
namespace omg::transport {
Network::Network(const architecture::Campus &c, architecture::Research &field,
                 const Route &b1, Id id)
    : seed(id) {
  using enum Zone;
  using enum Service;
  auto key = [&](unsigned group, unsigned i) {
    return city::derive(seed, group, i);
  };

  auto sample = [&](unsigned idx) { return geology::fraction(key(500, idx)); };
  double works = pitch * .875, hub = pitch * (3.5 + int(sample(1) * 2)),
         terminal = hub + pitch * (9 + int(sample(2) * 3));
  metro.x = {works, hub, terminal};
  mineX = gateway.x - field.mine.drift.portal.x;
  warehouseX = pitch * 2. - 20;
  auto district = [&](Zone z, Point p, std::vector<Id> facilities = {}) {
    districts.push_back(
        {key(501, districts.size()), z, p, std::move(facilities)});
  };
  using enum architecture::Program;
  auto hall = [&](architecture::Program p) { return c.hall(p).building.id; };
  district(Industrial, gateway - c.hall(Assembly).entrance,
           {hall(Assembly), hall(Warehouse), hall(Stamping), c.plant});
  district(Industrial, gateway - c.hall(Machining).entrance,
           {hall(Machining), hall(Food)});
  district(Energy, gateway - architecture::powerSite::origin,
           {city::derive(c.plant, 734)});
  district(Research, gateway - Point(field.lab.lobby),
           {city::derive(c.plant, 731, 0), city::derive(c.plant, 731, 5)});
  district(Gateway, {terminal, -78});
  district(Commerce, {hub, 0});
  for (unsigned i = 0; i < 4; i++)
    for (unsigned j = 0; j < 4; j++) {
      Point p{(i + .28 + .42 * sample(4 + 4 * i + j)) * span / 4,
              (j - 1.76 + .43 * sample(24 + 4 * i + j)) * span / 4};
      district(j == 0 && i < 2    ? Industrial
               : (j + i) % 3 == 0 ? Commerce
                                  : Housing,
               p);
    }
  // Contiguous catchments, service frontage along the spine and setbacks at all
  // road junctions.
  for (int i = 0; i < 50; i++)
    for (int j = -25; j < 25; j++) {
      Point a{i * double(pitch), j * double(pitch)};
      boundaries[i * columns + (j + 25)] = blocks.size();
      junctions.push_back(a);
      auto middle = a + Point(pitch * .5);
      auto &d = *std::ranges::min_element(
          districts, {}, [&](auto &v) { return distance(middle, v.center); });
      auto zone = d.zone;
      if (!j || j == -1)
        zone = middle.x <= pitch * 3 ? Industrial
               : distance(Point(middle.x, 0), Point(hub, 0)) < pitch * 2
                   ? Commerce
                   : Housing;
      for (unsigned row = 0; row < 3; row++)
        for (unsigned col = 0; col < 3; col++) {
          Point p = a + Point(34. + 62 * col, 34. + 62 * row);
          // Shopfronts on the north side of the transfer boulevard, set
          // behind the entrance circulation strip and the return tracks.
          bool retail = j == 0 && row == 0 && p.x < terminal &&
                        std::abs(p.x - metro.x[metro.nearest(p.x)]) > 55.;
          if ((std::abs(p.y) < 78 && !retail) ||
              std::abs(p.y - greenway(p.x)) < 118. ||
              (!retail && p.y > 0 && p.y < 120 &&
               std::abs(p.x - metro.x[metro.nearest(p.x)]) < 62) ||
              (std::abs(p.x - terminal) < 325 && p.y < 0 && p.y > -180) ||
              (p.x > terminal && p.y < 0 && p.y > -122))
            continue;
          Id plot = key(502, ((i * 50 + j + 25) * 3 + row) * 3 + col);
          double density = geology::fraction(plot);
          bool mill = zone == Industrial || zone == Energy;
          Point half = mill ? Point(25, 22)
                            : Point(13 + 7 * density,
                                    12 + 6 * geology::fraction(plot + 1));
          double height = mill ? 10 + 9 * density
                               : 10 + (zone == Commerce ? 126 : 67) * density;
          if (!mill) {
            p += Point(geology::fraction(plot + 5) - .5,
                       geology::fraction(plot + 6) - .5) *
                 8.;
            double central = std::exp(-distance(middle, d.center) / 610.);
            height *= .63 + 1.75 * central;
          }
          if (retail) {
            p.y = 52.;
            half = {20.4, 13.5};
            height = 24. + 39. * density;
          }
          blocks.push_back({p, half, height, retail ? Commerce : zone, plot});
        }
    }
  boundaries.back() = blocks.size();
  auto route = [&](Service k, unsigned cap, unsigned cost,
                   unsigned fleet) -> Line & {
    auto &l = lines[unsigned(k)];
    l.id = k == B1 ? b1.id : key(503, unsigned(k));
    l.kind = k;
    l.capacity = cap;
    l.fareCents = cost;
    l.fleet = fleet;
    return l;
  };
  auto add = [](Line &l, std::string_view name, Point p, unsigned demand) {
    l.stops.push_back(
        {city::derive(l.id, 504, l.stops.size()), name, p, demand});
  };
  auto &first = route(B1, 48, 200, 1);
  first.dwell = 1008;
  for (int i = 0; i < 2; i++)
    add(first, i ? "Automotive" : "Residence",
        gateway - c.source.local(b1.stops[i].platform), 18);
  for (int i = 0; i < 2; i++) {
    for (auto &samplePoint : b1.legs[i])
      factoryRoad[i].push_back(gateway - c.source.local(Point(samplePoint.p)));
    double d = b1.legs[i].back().station;
    first.edges.push_back({first.stops[i].id, first.stops[1 - i].id, d,
                           unsigned(ceil((d / 6. + 6. / 1.65) * 60))});
    first.period += first.dwell + first.edges.back().ticks;
  }
  auto bus = [&](Service k, double y, double x, double mid, double end) {
    auto &l = route(k, 48, 200, 2);
    add(l, k == B2 ? "Machining / Food" : "Research / Power", {x, -y}, 24);
    add(l, k == B2 ? "Central M1" : "North Residences", {mid, -y}, 29);
    add(l, k == B2 ? "Commerce" : "HSR / Power", {end, y}, 19);
    add(l, l.stops[1].name, {mid, y}, 27);
    l.epoch = 16800;
    l.schedule(11.);
  };
  bus(B2, 6, works, hub, hub + 3 * pitch);
  bus(B3, 10, works - 27, hub + 4 * pitch, terminal);
  // The return direction follows two north-south collectors and the residential
  // cross street.
  auto &loop = lines[unsigned(B3)];
  loop.stops[3].platform.y = crossStreet + 3.;
  auto cornered = [&](unsigned leg, Point corner1, Point corner2) {
    auto &path = ring[leg - 2];
    auto addSample = [&](Point p) {
      V v(p, 0);
      path.push_back(
          {path.empty() ? 0. : path.back().station + distance(v, path.back().p),
           v});
    };
    auto source = loop.stops[leg].platform,
         target = loop.stops[(leg + 1) % 4].platform;
    addSample(source);
    auto arc = [&](Point a, Point o, Point z) {
      V from = V(normalize(a - o), 0) * 11., to = V(normalize(z - o), 0) * 11.;
      for (int i = 0; i <= 40; i++) {
        double t = i * std::numbers::pi / 80;
        addSample(o + Point((1 - sin(t)) * from + (1 - cos(t)) * to));
      }
    };
    arc(source, corner1, corner2);
    arc(corner1, corner2, target);
    addSample(target);
    auto &edge = loop.edges[leg];
    loop.period -= edge.ticks;
    edge.length = path.back().station;
    edge.ticks = unsigned(std::ceil((edge.length / 11. + 11. / 1.32) * 60));
    loop.period += edge.ticks;
  };
  double cross = loop.stops[3].platform.y;
  cornered(2, {westStreet(), 10.}, {westStreet(), cross});
  cornered(3, {eastStreet, cross}, {eastStreet, -10.});
  auto &sub = route(Metro, 280, 300, 1);
  for (int i : {0, 1, 2, 1})
    add(sub, std::array{"Automotive", "Central", "HSR / Power"}[i],
        {metro.x[i], railY}, 62);
  sub.schedule(19.);
  auto &cargo = route(Freight, 16, 0, 1);
  add(cargo, "FE1", {mineX, -3.5}, 0);
  add(cargo, "Inbound", {warehouseX, -30}, 0);
  cargo.schedule(12.);
  auto &hsr = route(HighSpeed, 112, 2000, 1);
  add(hsr, "Industrial City", {terminal + 16, platformY}, 76);
  add(hsr, "Harbor City", {terminal + 16 + runLength, platformY}, 68);
  Diagram express(Train::G101);
  hsr.dwell = express.dwell;
  for (int i : {0, 1})
    hsr.edges.push_back(
        {hsr.stops[i].id, hsr.stops[1 - i].id, runLength, express.travel});
  hsr.period = express.cycle();
  metro.reserve(field.occupancy, seed, V(gateway, 0));
  // Only foundations in the rail right-of-way need to enter the local
  // occupancy index. The rest are spatially partitioned by street block.
  for (auto &b : blocks)
    if (b.center.x < terminal + 70 && b.center.y >= 0 && b.center.y < 125 &&
        !field.occupancy.reserve(foundation(b)))
      throw std::logic_error(
          "reserved metro corridor overlaps a city foundation");
}
underground::Reservation Network::foundation(const Plot &b) const {
  auto local = gateway - b.center;
  return {city::derive(b.id, 582),
          b.id,
          underground::Purpose::Foundation,
          {V(local - b.half, -2.4), V(local + b.half, 0)},
          .35,
          3,
          {},
          {}};
}
double Network::greenway(double x) const {
  return 1450. + 428. * sin(x / 1037. + geology::fraction(seed)) +
         117. * sin(x / 478.);
}
Point Network::stop(Service s, unsigned i) const {
  auto p = line(s).stops.at(i).platform;
  if (s == Service::Metro)
    return {p.x + metroDoor, p.y - 2.45};
  double dir = p.y < 0 ? 1. : -1.;
  return p + Point(doorX * dir, -2.08 * dir);
}
std::optional<double> Network::ground(Point p, bool paid,
                                      double current) const {
  if (p.x < 0 || p.x >= span || p.y < -span * .5 || p.y >= span * .5)
    return {};
  if (std::abs(p.y - 14.24) < .446 &&
      std::abs(std::abs(p.x - metro.x[metro.nearest(p.x)]) - 5.74) < .811)
    return {};
  if (p.y > 14 && p.y < 84 && std::abs(p.x - metro.x[metro.nearest(p.x)]) < 34)
    return metro.ground(p, paid, current);

  unsigned cell =
      unsigned(p.x / pitch) * columns + unsigned(floor(p.y / pitch) + 25);
  for (unsigned i = boundaries[cell]; i < boundaries[cell + 1]; i++) {
    auto &b = blocks[i];
    if (glm::all(glm::lessThan(glm::abs(p - b.center), b.half + .28)))
      return {};
  }
  if (std::abs(p.y - greenway(p.x)) < 52 &&
      std::abs(std::remainder(p.x, 4. * pitch)) > 8)
    return {};
  if (std::abs(p.x - (warehouseX - 38)) < 44.93 && std::abs(p.y + 53.) < 9.85)
    return {};
  if (std::abs(p.y + 39.) < 4.7 && std::abs(p.x - warehouseX + 5) < 8.1)
    return {};
  if (p.x < warehouseX + 65 && freightPose(p.x).origin.z < 2.6 &&
      std::abs(p.y - freightPose(p.x).origin.y) < 3.52)
    return {};
  if (p.x > metro.x[2] - 40 &&
      ((p.y > platformY - 7.15 && p.y < platformY + 1.96) ||
       std::abs(p.y - platformY + 30) < 2.15 ||
       std::abs(p.y - platformY + 40) < 2.6))
    return {};
  if (std::abs(p.x - metro.x[2] + 40) < 1.45 && std::abs(p.y + 80) < 19.8)
    return {};
  if (p.x >= metro.x[2] - 40 && p.x <= metro.x[2] + 56 &&
      std::abs(std::remainder(p.x - metro.x[2], 8.)) < .75 &&
      std::abs(std::abs(p.y + 80) - 12.5) < .76)
    return {};
  auto hsr = p - Point(metro.x[2], -80);
  if (hsr.x >= -40 && hsr.x <= 56) {
    if (std::abs(std::abs(hsr.y) - 18.411) < .39 &&
        !(hsr.y > 0 && hsr.x > 16.3 && hsr.x < 23.7))
      return {};
    if (std::abs(std::abs(hsr.y) - 14.61) < .65 &&
        std::abs(std::remainder(hsr.x - 4, 8.)) < 1.61)
      return {};
    if (std::abs(std::abs(hsr.y) - 8.4) < 4.05 &&
        (std::abs(hsr.x + 35.7) < .96 || std::abs(hsr.x + 27.7) < 1.18))
      return {};
  }
  for (auto k : {Service::B2, Service::B3})
    for (auto &stop : line(k).stops) {
      auto center = stop.platform;
      auto dir = std::copysign(1., center.y);
      if (k == Service::B2 && std::abs(p.y - 11.99 * dir) < .26 &&
          p.x > center.x + 16 && p.x < center.x + 26.45)
        return {};
      center.y += std::copysign(2.08, center.y);
      if (std::abs(p.x - center.x) < 6.6 && std::abs(p.y - center.y) < .522)
        return .105;
    }
  return 0.;
}
} // namespace omg::transport
