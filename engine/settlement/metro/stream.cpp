#include "engine/settlement/metro/stream.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace omg::city::metro {
SpatialIndex::SpatialIndex(const Plan &p)
    : revision(p.revision), streets(p.cells.size()) {
  if (!p.side || p.side * size_t(p.side) != p.cells.size())
    throw std::invalid_argument("incomplete metropolitan raster");
  for (unsigned i = 0; i < p.streets.size(); ++i)
    streets.at(p.streets[i].cell).push_back(i);
  // Bounds are from the warped chart. Neither row spacing nor tile numbers
  // are reliable distance tests at a coastline or at a planet face edge.
  constexpr unsigned span = 12;
  for (unsigned y = 0; y < p.side; y += span)
    for (unsigned x = 0; x < p.side; x += span) {
      auto &chunk = chunks.emplace_back();
      chunk.minimum = Point(std::numeric_limits<double>::max());
      chunk.maximum = -chunk.minimum;
      for (unsigned j = y; j < std::min(p.side, y + span); ++j)
        for (unsigned k = x; k < std::min(p.side, x + span); ++k) {
          auto id = j * p.side + k;
          chunk.cells.push_back(id);
          for (auto q : p.cells[id].corners) {
            chunk.minimum = glm::min(chunk.minimum, q);
            chunk.maximum = glm::max(chunk.maximum, q);
          }
        }
    }
}

std::vector<Selection> SpatialIndex::select(const Plan &p, Point eye,
                                            double altitude,
                                            StreamBudget budget) const {
  if (revision != p.revision || !std::isfinite(glm::length(eye)) ||
      !(altitude >= 0. && std::isfinite(altitude)) ||
      !(budget.districtRadius >= budget.neighborhoodRadius &&
        budget.neighborhoodRadius >= budget.buildingRadius &&
        budget.buildingRadius > 0. && std::isfinite(budget.districtRadius)))
    throw std::invalid_argument("invalid metropolitan cover query");
  if (!budget.pages || altitude > budget.districtRadius)
    return {};
  using Candidate = std::pair<double, unsigned>;
  std::vector<Candidate> order;
  for (auto &chunk : chunks) {
    if (glm::distance(eye, glm::clamp(eye, chunk.minimum, chunk.maximum)) >
        budget.districtRadius)
      continue;
    for (auto i : chunk.cells) {
      auto &c = p.cells[i];
      if (!c.built() && c.pattern != Pattern::Farmland && streets[i].empty())
        continue;
      // Use the distance to the closest point on the actual cell. This
      // includes both owners when standing on a shared street.
      bool inside = true;
      double distance = std::numeric_limits<double>::infinity();
      for (unsigned k = 0; k < 4; ++k) {
        auto a = c.corners[k], e = c.corners[(k + 1) % 4] - a;
        auto v = eye - a;
        inside &= (e.x * v.y - e.y * v.x >= 0.);
        distance = std::min(
            distance,
            glm::length(
                v - e * std::clamp(glm::dot(v, e) / glm::dot(e, e), 0., 1.)));
      }
      auto d = std::hypot(inside ? 0. : distance, altitude);
      if (d <= budget.districtRadius)
        order.emplace_back(d, i);
    }
  }
  std::ranges::sort(order);
  std::vector<Selection> result;
  result.reserve(std::min<size_t>(order.size(), budget.pages));
  auto snapped = glm::round(eye / 64.) * 64.;
  for (auto [distance, i] : order) {
    if (result.size() >= budget.pages)
      break;
    if (distance <= budget.buildingRadius && budget.facades) {
      --budget.facades;
      result.push_back({i, Lod::Building, snapped});
    } else
      result.push_back({i, distance <= budget.neighborhoodRadius
                               ? Lod::Neighborhood
                               : Lod::District});
  }
  return result;
}
Id editId(const Changes &changes) {
  Id id = derive(changes.base, 974, changes.revision);
  for (auto [parcel, edit] : changes.parcels) {
    id = derive(id, 975, parcel);
    id = derive(id, 976, Id(edit.rgb) | (Id(edit.demolished) << 32));
  }
  return id;
}
Id pageKey(const Plan &p, const Selection &s, Id edits) {
  Id id = derive(derive(p.revision, 977, p.cells.at(s.cell).id), 978,
                 unsigned(s.lod));
  if (s.lod == Lod::Building)
    for (double v : {s.focus.x, s.focus.y})
      id = derive(id, 979, std::bit_cast<Id>(v == 0. ? 0. : v));
  return derive(id, 980, edits);
}
} // namespace omg::city::metro
