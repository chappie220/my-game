#include "engine/settlement/interior.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg::city {
namespace {
// Work in the edge frame. Clip each neighbour edge to the span of the
// facade before measuring the depth of the separating alley.
struct Exposure {
  Point a, along, outward;
  double length;
  Exposure(Point start, Point end)
      : a(start), along(glm::normalize(end - start)),
        outward(along.y, -along.x), length(glm::distance(start, end)) {}

  double clearance(std::span<const Building> block, Id self) const {
    double gap = std::numeric_limits<double>::infinity();
    for (const auto &other : block) {
      if (other.id == self)
        continue;
      for (unsigned i = 0; i < 4; ++i) {
        Point p = other.footprint[i] - a, q = other.footprint[(i + 1) % 4] - a;
        auto x = glm::dot(p, along), y = glm::dot(q, along);
        if (x > y) {
          std::swap(x, y);
          std::swap(p, q);
        }
        if (y <= 0 || x >= length)
          continue;
        double a0 = glm::dot(p, outward), a1 = glm::dot(q, outward);
        if (x < 0)
          a0 = std::lerp(a0, a1, -x / (y - x));
        if (y > length)
          a1 = std::lerp(a0, a1,
                         (length - std::max(0., x)) / (y - std::max(0., x)));
        if (std::max(a0, a1) > 0)
          gap = std::min(gap, std::max(0., std::min(a0, a1)));
      }
    }
    return gap;
  }

  // A corner needs an actual second street running alongside the wall.
  // A service alley, a footpath or a road beyond another lot does not count.
  bool facesRoad(const Graph &g, const Parcel &lot, double gap) const {
    for (unsigned i = 0; i < g.edges.size(); ++i) {
      const auto &e = g.edges[i];
      if (i == lot.edge || e.road == Road::Path || e.road == Road::Service ||
          e.road == Road::Highway)
        continue;
      for (size_t j = 1; j < e.line.size(); ++j) {
        auto v = e.line[j] - e.line[j - 1];
        double run = glm::dot(v, along);
        if (std::abs(run) < .90 * glm::length(v))
          continue;
        const auto p = e.line[j - 1] - a;
        double t = (.5 * length - glm::dot(p, along)) / run;
        if (t < 0 || t > 1)
          continue;
        const auto distance = glm::dot(p + v * t, outward);
        double setback = distance - e.width * .5;
        if (setback >= 0 && setback < lot.setback + 4. && distance < gap)
          return true;
      }
    }
    return false;
  }
};
} // namespace

void classifyFacades(std::span<Building> buildings, const Graph &graph,
                     std::span<const Parcel> parcels) {
  for (auto &b : buildings) {
    const auto lot = std::ranges::find(parcels, b.parcel, &Parcel::id);
    if (lot == parcels.end())
      throw std::logic_error("missing frontage parcel");
    WallRoles walls{WallRole::Frontage, WallRole::Secondary, WallRole::Rear,
                    WallRole::Secondary};
    for (unsigned side : {1u, 3u}) {
      Exposure exposure(b.footprint[side], b.footprint[(side + 1) % 4]);
      const auto gap = exposure.clearance(buildings, b.id);
      if (gap < 5.)
        walls[side] = WallRole::Gable;
      else if (exposure.facesRoad(graph, *lot, gap))
        walls[side] = WallRole::StreetSide;
      else if ((derive(b.designKey(), 1293, side) & 7) == 0)
        walls[side] = WallRole::Gable;
    }
    b.walls = walls;
  }
}

// Fill the window schedule only after the entrance, floor setbacks and
// partitions are known. No window is allowed to straddle a partition.
void layOutWindows(Envelope &e, const Building &b) {
  using home::Purpose;
  const auto plan = home::layout(e, 0.);
  const bool residential = b.use == Use::House || b.use == Use::Apartment;
  const bool office = b.use == Use::Office || b.use == Use::Civic;
  for (unsigned k = 0; k < e.floors.size(); ++k) {
    const auto &floor = e.floors[k];
    const auto height = floor.ceiling - floor.base + .20;
    for (unsigned side = 0; side < 4; ++side) {
      const auto role = (*b.walls)[side];
      if (role == WallRole::Gable)
        continue;
      auto a = floor.boundary[side], z = floor.boundary[(side + 1) % 4];
      const auto length = glm::distance(a, z);
      const auto along = (z - a) / length;
      const glm::dvec3 n{along.y, -along.x, 0};
      const bool main = role == WallRole::Frontage;
      const bool corner = role == WallRole::StreetSide;
      const bool display = !k && (main || corner) &&
                           (b.use == Use::Shop || b.use == Use::Office);
      const auto key = derive(b.designKey(), 1295, side);
      const double pier = std::min(.98, .12 * length);
      unsigned bay = 0;
      auto cut = [&](double x, double width, double sill, double head) {
        auto point = [&](double dx, double h) {
          return glm::dvec3(a + along * dx, floor.base + h) -
                 n * (e.wallThickness * .5);
        };
        const bool vent = b.use != Use::Factory;
        e.windows.push_back({derive(floor.id, 1297 + side, ++bay),
                             k,
                             side,
                             {point(x, sill), point(x + width, sill),
                              point(x + width, head), point(x, head)},
                             n,
                             vent});
      };

      // A structural bay can serve a room or a non-enterable shell. Keep
      // full-height shopfronts on actual street edges only.
      auto span = [&](double left, double right,
                      std::optional<Purpose> purpose) {
        double available = right - left;
        bool hall = purpose == Purpose::Hall;
        if (hall && (!main || !k))
          return;
        bool service = role == WallRole::Secondary;
        bool bath = purpose == Purpose::Bath;
        double sill = display                       ? .44
                      : service                     ? 1.27
                      : bath                        ? 1.36
                      : purpose == Purpose::Kitchen ? 1.05
                      : office                      ? .75
                                                    : .74;
        double head = height - (display ? .59 : service ? .48 : .34);
        const auto variation = .018 * double((key >> 6) % 4);
        double share = display               ? .72
                       : hall                ? .43
                       : service             ? .31
                       : bath                ? .45
                       : office              ? (main ? .64 : .57)
                       : b.use == Use::House ? (main ? .506 : .512) + variation
                                             : (main ? .473 : .49) + variation;
        if (!purpose && residential)
          share = main ? .41 : .37;
        int count = service || hall || bath ? 1
                    : purpose               ? (available > 7.4 ? 2 : 1)
                                            : std::max(1, int(available / 4.1));
        const double pitch = available / count;
        for (int j = 0; j < count; ++j) {
          const double lo = std::max(pier, left + j * pitch + .11);
          const double hi =
              std::min(length - pier, left + (j + 1) * pitch - .11);
          // A very narrow wing still needs daylight. Limit the corner pier
          // to the residual wall outside a small operable light.
          double l = lo, r = hi;
          if (hi - lo < .60) {
            l = left + j * pitch + .11;
            r = left + (j + 1) * pitch - .11;
          }
          double width = std::min({r - l, std::max(.54, pitch * share),
                                   service   ? 1.83
                                   : display ? 3.45
                                   : office  ? 3.35
                                             : 2.95});
          if (width < .48)
            continue;
          const double offset = service ? .35 + .15 * ((key >> 4) % 3) : .5;
          cut(l + (r - l - width) * offset, width, sill, head);
        }
      };
      if (!plan) {
        // Factories, courtyard plans and sealed shells have no room graph.
        if (main && !k) {
          span(0., length * .5 - 1., {});
          span(length * .5 + 1., length, {});
        } else
          span(0., length, {});
        continue;
      }
      const auto &level = plan->levels[k].inside;
      const bool high = side == 1 || side == 2;
      const unsigned normal = 1 - side % 2;
      const double boundary = (high ? level.hi : level.lo)[normal];
      for (auto &room : plan->rooms) {
        if (room.floor != k)
          continue;
        const auto &box = room.clear;
        if (std::abs((high ? box.hi : box.lo)[normal] - boundary) > 1.e-5)
          continue;
        // The rear wing gets first choice of a high side light.
        if (role == WallRole::Secondary) {
          if (room.purpose == Purpose::Hall)
            continue;
          const bool fullDepth = box.size().y > level.size().y - .01;
          if (!fullDepth && box.lo.y < level.lo.y + .01)
            continue;
          if (fullDepth && (key & 1) && !office)
            continue;
        }
        double x = glm::dot(Point(plan->world(box.lo)) - a, along);
        double y = glm::dot(Point(plan->world(box.hi)) - a, along);
        span(std::min(x, y), std::max(x, y), room.purpose);
      }
    }
  }
}
} // namespace omg::city
