#include "engine/settlement/home_state.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace omg::city::home {
namespace {
void require(bool valid) {
  if (!valid)
    throw std::invalid_argument("invalid home air network");
}

template <typename T> void uniqueIds(const std::vector<T> &items) {
  std::set<Id> ids;
  for (auto &item : items)
    require(item.id && ids.insert(item.id).second);
}

size_t zone(const Plan &p, Id id) {
  auto it = std::ranges::find(p.rooms, id, &Room::id);
  require(id && it != p.rooms.end());
  return size_t(it - p.rooms.begin());
}

double volume(const Room &r) {
  auto d = r.clear.size();
  require(d.x > 0 && d.y > 0 && d.z > 0);
  return d.x * d.y * d.z;
}

double glazingArea(const Window &w) {
  auto d = w.opening.size();
  auto width = w.wall % 2 ? d.y : d.x;
  require(w.wall < 4 && width > 0 && d.z > 0);
  return width * d.z;
}

constexpr double lampWatts = 12.;
} // namespace

bool initiallyOpen(const Plan &p, const Door &door) {
  if (!door.from)
    return false;
  auto purpose = p.rooms[zone(p, door.to)].purpose;
  return purpose == Purpose::Workshop || purpose == Purpose::Reception ||
         purpose == Purpose::Living || purpose == Purpose::Shop ||
         purpose == Purpose::Kitchen;
}

State initial(const Plan &p, env::Outdoor outside) {
  require(p.building && !p.rooms.empty());
  uniqueIds(p.rooms);
  uniqueIds(p.doors);
  uniqueIds(p.windows);
  State s;
  s.air.reserve(p.rooms.size());
  s.lights.assign(p.rooms.size(), p.powered);
  s.windows.resize(p.windows.size());
  for (auto &r : p.rooms) {
    require(r.floor < p.levels.size());
    auto &level = p.levels[r.floor].inside;
    auto d = r.clear.size();
    auto &air = s.air.emplace_back(env::room(volume(r), outside));
    // Exposed walls, foundation and roof conduct to the ambient reservoir.
    // Thermal mass scales with floor area, infiltration with room volume.
    double facade = 0.;
    for (int i : {0, 1}) {
      if (std::abs(level.lo[i] - r.clear.lo[i]) < .01)
        facade += d[1 - i] * d.z;
      if (std::abs(level.hi[i] - r.clear.hi[i]) < .01)
        facade += d[1 - i] * d.z;
    }
    air.conductance = .7 * facade + .5 * d.x * d.y *
                                        (int(r.floor == 0) +
                                         int(r.floor + 1 == p.levels.size()));
    air.capacity = 32000. * d.x * d.y;
    air.leakage = air.volume * (.18 / 3600.);
    air.equipment = p.powered ? lampWatts : 0.;
  }
  for (auto &w : p.windows) {
    auto &air = s.air[zone(p, w.room)];
    auto area = glazingArea(w);
    // Extra conduction relative to wall, mean solar gain over orientations.
    air.conductance += 2. * area;
    air.glazing += .28 * area;
  }
  for (auto &door : p.doors) {
    auto open = initiallyOpen(p, door);
    s.doors.push_back(double(open));
    s.targetDegrees.push_back(open ? Door::full : 0);
  }
  ventilate(p, s, outside, 0, 0);
  return s;
}

void ventilate(const Plan &p, State &s, env::Outdoor outside, double seconds,
               Id occupant) {
  require(!p.rooms.empty() && s.air.size() == p.rooms.size() &&
          s.lights.size() == p.rooms.size() &&
          s.windows.size() == p.windows.size() &&
          s.doors.size() == p.doors.size() &&
          s.targetDegrees.size() == p.doors.size() && s.validBolt(p));
  // Dynamic controls and the solver commit together, even if a later link or
  // the solver budget is invalid. Zero seconds only validates the network.
  auto air = s.air;
  if (occupant)
    zone(p, occupant);
  for (size_t i = 0; i < air.size(); ++i) {
    require(air[i].volume == volume(p.rooms[i]));
    air[i].window = 0;
    air[i].occupants = p.rooms[i].id == occupant;
    air[i].equipment = p.powered && s.lights[i] ? lampWatts : 0.;
  }
  // Effective velocities in m/s times open area. A sliding window exposes
  // half its glazing; exterior doors exchange with the same outdoor air.
  for (size_t i = 0; i < p.windows.size(); ++i) {
    auto &w = p.windows[i];
    if (s.windows[i]) {
      require(w.operable);
      air[zone(p, w.room)].window += .1 * .5 * glazingArea(w);
    }
  }
  std::vector<env::Door> links;
  links.reserve(p.doors.size() + p.stairs.size());
  for (size_t i = 0; i < p.doors.size(); ++i) {
    auto &door = p.doors[i];
    auto d = door.passage().size();
    auto area = d.z * std::max(d.x, d.y);
    require(area > 0 && std::isfinite(area) && s.doors[i] >= 0 &&
            s.doors[i] <= 1 && s.targetDegrees[i] <= Door::full &&
            s.targetDegrees[i] % Door::notch == 0);
    auto to = zone(p, door.to);
    double flow = .10 * area * std::sin(std::abs(door.angle(s.doors[i])));
    if (door.from)
      links.push_back({zone(p, door.from), to, flow});
    else
      air[to].window += flow;
  }
  auto landing = [&](const Room &r) {
    return r.purpose == Purpose::Hall ||
           (p.planetary && r.id == derive(p.levels[r.floor].id, 971));
  };
  for (auto &stair : p.stairs) {
    auto a = zone(p, stair.lower), b = zone(p, stair.upper);
    auto area = stair.well.size().x * (stair.landing - stair.well.lo.y);
    require(area > 0 && std::isfinite(area) && landing(p.rooms[a]) &&
            landing(p.rooms[b]) && p.rooms[a].floor + 1 == p.rooms[b].floor);
    links.push_back({a, b, .018 * area});
  }
  for (const auto &level : p.levels) {
    if (!level.court)
      continue;
    // Open galleries exchange air directly with the courtyard as well as
    // with each other. The aperture above the guard has no operable sash.
    for (auto span : {0u, 5u, 6u, 7u}) {
      const double width =
          span < 6 ? level.court->size().x : level.court->size().y;
      air[zone(p, derive(level.id, 971, span))].window +=
          .1 * width * (level.court->size().z - 1.10);
    }
    for (auto end : {0u, 5u})
      for (auto side : {6u, 7u})
        links.push_back({zone(p, derive(level.id, 971, end)),
                         zone(p, derive(level.id, 971, side)), .18});
  }
  env::indoorStep(air, links, outside, seconds);
  if (seconds > 0)
    s.air = std::move(air);
}
} // namespace omg::city::home
