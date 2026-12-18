#include "engine/architecture/research.hpp"
#include "engine/architecture/power_site.hpp"
namespace omg::architecture {
using namespace underground;
Research::Research(const Campus &c, const city::Snapshot &s,
                   const planet::Definition &def) {
  auto tangent =
      planet::Tangent::at(s.site.candidates.at(*s.site.chosen).up * def.radius);
  survey = {def,
            {tangent.planet(c.source.frame.origin),
             tangent.axes * c.source.frame.axes},
            s.site.layout.id};
  auto put = [&](Id id, Purpose purpose, V lo, V hi, int priority) {
    auto result = occupancy.reserve(
        {id, c.plant, purpose, {lo, hi}, .45, priority, {}, {}});
    if (!result)
      throw std::runtime_error("underground reservation conflict " +
                               std::to_string(id));
  };
  for (auto &h : c.halls) {
    V center{h.yard({0, h.depth * .5}), 0}, extent{h.width / 2, h.depth / 2, 0};
    put(h.building.id, Purpose::Foundation,
        center - extent - V(0, 0, h.frame.plinth), center, 10);
  }
  // The west gate faces an existing surveyed street. Reserve its utility
  // crossing before placing the independent field parcels.
  auto &street = s.graph.edges;
  bool access = false;
  for (auto &e : street)
    for (size_t i = 1; i < e.line.size(); i++) {
      auto a = c.source.local(e.line[i - 1]), b = c.source.local(e.line[i]);
      if (std::min(a.y, b.y) <= 26. && std::max(a.y, b.y) >= 26. &&
          std::abs(a.x + 33.) < 5 && std::abs(a.x - b.x) < .5)
        access = true;
    }
  put(city::derive(c.plant, 734), Purpose::Foundation,
      V(powerSite::origin - Point(39, 53), -1.),
      V(powerSite::origin + Point(39, 0), 0.), 10);
  put(city::derive(c.plant, 733), Purpose::Utility, {-278, 22, -2.7},
      {-27, 23, -1.5}, 9);
  auto prospecting =
      prospect(survey, access ? std::optional(26.) : std::nullopt);
  if (!prospecting)
    throw std::runtime_error("unbuilt iron drift " +
                             std::to_string(int(prospecting.error())));
  mine = *prospecting;
  for (unsigned i = 0; i < 3; i++)
    routes[i] = skeleton(survey, Kind(i), {-182. - 40 * i, 38, 0});
  routes[3] = mine.drift;
  // Adjacent slabs share only a declared lift opening at their common face.
  for (int i = 0; i <= 5; i++) {
    auto use = [](int floor) {
      return floor == 1 ? Purpose::Parking : Purpose::Laboratory;
    };
    double top = i == 0 ? 13.6 : lab.z(i - 1), bottom = lab.z(i);
    Reservation floor{
        city::derive(c.plant, 731, i),
        c.plant,
        use(i),
        {lab.lobby + V(-13, 0, bottom), lab.lobby + V(13, 23, top)},
        .45,
        8,
        {},
        {}};
    if (i > 0)
      floor.ports.push_back({lab.lobby + V(0, 9, top), use(i - 1)});
    if (i < 5)
      floor.ports.push_back({lab.lobby + V(0, 9, bottom), use(i + 1)});
    if (!occupancy.reserve(floor))
      throw std::runtime_error("unbuilt laboratory floor " + std::to_string(i));
  }
  for (unsigned i = 0; i < 4; i++) {
    auto p = routes[i].portal;
    put(city::derive(c.plant, 732, i), i == 3 ? Purpose::Mine : Purpose::Cave,
        p + V(-15, 0, -9), p + V(15, 42, 16), 6);
  }
}
const Volume &Research::volume(unsigned i) const {
  if (!volumes[i])
    volumes[i] = std::make_shared<Volume>(routes[i]);
  return *volumes[i];
}
std::optional<unsigned> Research::branch(Point q) const {
  for (unsigned i = 0; i < 4; i++)
    if (std::abs(q.x - routes[i].portal.x) < 15.)
      return i;
  return {};
}
std::optional<double> Research::ground(Point q, const Lift &lift) const {
  if (powerSite::contains(q))
    return powerSite::clear(q) ? std::optional(0.) : std::nullopt;
  if (q.x > -27 || q.x < -279 || q.y < 21)
    return {};
  if (q.x > -45)
    return std::abs(q.y - 26.) < 1.48 ? std::optional(0.) : std::nullopt;
  if (q.y < 30.)
    return 0.;
  Point p = q - Point(lab.lobby);
  if (std::abs(p.x) < 13.3) {
    if (std::abs(std::abs(p.x) - 8.28) < 3.9 && p.y > -5.65 && p.y < -2.48)
      return {};
    for (double post : {2.04, 3.693})
      if (glm::distance(Point(std::abs(p.x), p.y), Point(post, -5.87)) < .35)
        return {};
    if (p.y < 0)
      return 0.;
    return lab.ground(p, lift);
  }
  auto i = branch(q);
  if (!i)
    return {};
  p -= Point(routes[*i].portal - lab.lobby);
  if (p.y < 0) {
    if (*i == 3 && std::abs(p.x) > 2.3) {
      // Staff entrance lies beyond the fenced stockpile on the east apron.
      if (p.x < 11.29 || p.x > 12.57)
        return {};
    }
    return 0.;
  }
  if (*i == 3 && p.x > 11.29 && p.x < 12.57 && p.y < .75)
    return 0.;
  if (*i == 3 && p.y > 33.3)
    return {};
  if (*i == 3 && std::abs(p.x) > 1.66 && p.y < 19)
    return {};
  return volume(*i).ground(p);
}
double Research::daylight(Point q, const Lift &lift) const {
  if (auto i = branch(q))
    return routes[*i].daylight(q.y - routes[*i].portal.y);
  return 1. - glm::smoothstep(0., 3., -lift.height);
}
} // namespace omg::architecture
