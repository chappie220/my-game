#include "engine/architecture/workshop.hpp"
#include "engine/industry/robot.hpp"
#include "engine/settlement/scenarios.hpp"
#include <algorithm>
#include <tuple>
namespace omg::architecture {
city::Snapshot manufacturing(unsigned workers) {
  auto &study = city::study("manufacturing");
  city::Scheduling schedule;
  schedule.workers = workers;
  auto plan = city::planSettlements(study.config(), schedule);
  city::Request request;
  request.config = city::localStudy(study, plan);
  return city::generate(request);
}
bool Room::clear(Point q, bool doorOpen) const {
  constexpr double radius = .24;
  if (q.y < -.34) {
    const double fromKerb = q.y + approach;
    if (fromKerb < -.24 || std::abs(q.x) > width * .5)
      return false;
    if (std::abs(q.x) > 1.1 && fromKerb > 2.92)
      return false;
    return !(q.x > 1.21 && q.x < 5.97 && fromKerb > .51 && fromKerb < 2.65);
  }
  if (q.y < .34 && (!doorOpen || std::abs(q.x) > .65))
    return false;
  if (std::abs(q.x) > width * .5 - .36 || q.y > depth - .36)
    return false;
  for (auto &b : furniture)
    if (glm::all(glm::lessThan(glm::abs(q - b.center), b.half + radius)))
      return false;
  return true;
}
double Room::floor(Point q) const {
  return rise * std::clamp(-q.y / approach, 0., 1.);
}
namespace {
struct Candidate {
  Room room;
  transport::Stop stop;
};
std::optional<Candidate> fit(const city::Snapshot &s, const city::Building &b,
                             Id domain) {
  bool factory = b.use == city::Use::Factory;
  auto &f = b.footprint;
  double w = glm::distance(f[0], f[1]), d = glm::distance(f[1], f[2]);
  if (factory ? (w < 13 || d < 11.4 || b.height < 5.8) : (w < 8 || d < 6))
    return {};
  auto stop = transport::stop(s, b, domain);
  if (!stop)
    return {};
  Point u = glm::normalize(f[1] - f[0]), v{-u.y, u.x};
  auto delta = b.entrance - stop->platform;
  double run = glm::dot(delta, v),
         rise = (*s.grid)(stop->platform).height + .18 - b.base;
  if (run < 3.55 || std::abs(rise) > .23 * run ||
      std::abs(glm::dot(delta, u)) > .1)
    return {};
  Room room{b.id,     {{b.entrance, b.base}, {{u, 0}, {v, 0}, {0, 0, 1}}},
            w,        d,
            b.height, run,
            rise,     {},
            factory};
  if (factory) {
    // Keep the operator aisle separate from the guarded cell and both racks.
    room.furniture = {
        {{-2, 5}, {1.2, .07}, 1.1},       {{1.6, 5}, {1.6, .07}, 1.1},
        {{-3.2, 7.7}, {.07, 2.7}, 1.1},   {{3.2, 7.7}, {.07, 2.7}, 1.1},
        {{0, 10.4}, {3.2, .07}, 1.1},     {{.97, 4.34}, {.57, .32}, 1.08},
        {{-4.8, 7.5}, {.7, 2.4}, 2.9},    {{4.8, 7.5}, {.7, 2.4}, 2.9},
        {{-3.65, 2.8}, {1.15, .49}, .91}, {{0, 7.7}, {.5, .5}, .5}};
    Point centroid{};
    for (auto p : b.serviceBay)
      centroid += p * .25;
    room.bayX = glm::dot(centroid - b.entrance, u) > 0 ? 3.9 : -3.9;
    for (unsigned i = 0; i < 3; i++) {
      auto tcp = industry::nest(i);
      room.furniture.push_back({Point(base + tcp), {.40, .39}, tcp.z - .12});
    }
  } else {
    room.furniture = {{{-2.23, 3.47}, {.91, 1.07}, .54},
                      {{2.37, 2.42}, {.59, 1.46}, .87},
                      {{-2.42, .87}, {1., .32}, .83},
                      {{2.54, d - .6}, {1.1, .42}, 1.9}};
  }
  for (double y = -run; y <= 3.86; y += .1) {
    if (!room.clear({0, y}, true))
      return {};
    auto p = room.world({0, y});
    if ((*s.grid)(Point(p)).height > p.z + .04)
      return {};
    for (auto &other : s.buildings) {
      if (other.id == b.id)
        continue;
      auto &corners = other.footprint;
      auto deltaP = Point(p) - corners[0];
      auto a = corners[1] - corners[0], c = corners[3] - corners[0];
      auto within = [&](Point axis) {
        double x = glm::dot(deltaP, glm::normalize(axis));
        return x > -.26 && x < glm::length(axis) + .26;
      };
      if (within(a) && within(c))
        return {};
    }
  }
  return Candidate{room, *stop};
}
} // namespace
Site select(const city::Snapshot &s) {
  industry::verifyProgram();
  std::vector<Candidate> homes, works;
  auto domain = city::derive(s.site.layout.id, 1200);
  for (auto &b : s.buildings) {
    if (b.use == city::Use::Factory) {
      auto it = std::ranges::find(s.plants, b.id, &city::Plant::building);
      if (it == s.plants.end())
        throw std::logic_error("missing factory commission");
      if (it->operational)
        if (auto c = fit(s, b, domain))
          works.push_back(*c);
    } else if (b.use == city::Use::House || b.use == city::Use::Apartment) {
      if (auto c = fit(s, b, domain))
        homes.push_back(*c);
    }
  }
  std::optional<Site> best;
  std::tuple<double, Id, Id> score;
  for (auto &h : homes)
    for (auto &w : works) {
      auto bus = transport::connect(s, h.stop, w.stop);
      if (!bus)
        continue;
      auto rank =
          std::tuple{bus->legs[0].back().station + bus->legs[1].back().station +
                         h.room.approach + w.room.approach,
                     h.room.building, w.room.building};
      if (!best || rank < score) {
        score = rank;
        best = Site{*std::ranges::find(s.plants, w.room.building,
                                       &city::Plant::building),
                    {h.room, w.room},
                    std::move(*bus)};
      }
    }
  if (!best)
    throw std::runtime_error("no swept industrial bus circuit: homes=" +
                             std::to_string(homes.size()) +
                             " works=" + std::to_string(works.size()));
  return std::move(*best);
}
} // namespace omg::architecture
