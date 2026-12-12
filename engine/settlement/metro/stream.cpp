#include "engine/settlement/metro/stream.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace omg::city::metro {
SpatialIndex::SpatialIndex(const Plan &p)
    : revision(p.revision), streets(p.cells.size()), banks(p.cells.size()) {
  if (!p.side || p.side * size_t(p.side) != p.cells.size())
    throw std::invalid_argument("incomplete metropolitan raster");
  for (unsigned i = 0; i < p.streets.size(); ++i) {
    streets.at(p.streets[i].cell).push_back(i);
    if (p.streets[i].crossing == Crossing::RiverBridge)
      bridges.push_back(i);
  }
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
          const auto &c = p.cells[id];
          // Inside the survey incision includes the corners. Outside, a
          // narrow channel can miss the centre of a refined valley patch.
          const auto &f = p.region.features;
          auto kelvin = f.temperature - .0065 * (c.elevation - f.elevation);
          banks[id] = c.canopy < .04f && !c.frozenSoil && c.vegetation > .06f &&
                      kelvin > 270. && kelvin < 319. &&
                      ((c.pattern == Pattern::Natural &&
                        (c.terrain == GroundType::River ||
                         c.terrain == GroundType::Wetland)) ||
                       (c.pattern == Pattern::Outside &&
                        c.terrain == GroundType::Land && c.incision > .62));
          for (auto q : c.corners) {
            chunk.minimum = glm::min(chunk.minimum, q);
            chunk.maximum = glm::max(chunk.maximum, q);
          }
        }
    }
}

unsigned SpatialIndex::locate(const Plan &p, Point eye) const {
  if (revision != p.revision || !std::isfinite(glm::length(eye)))
    throw std::invalid_argument("invalid metropolitan lookup");
  for (const auto &chunk : chunks) {
    if (eye != glm::clamp(eye, chunk.minimum, chunk.maximum))
      continue;
    for (auto i : chunk.cells) {
      auto &c = p.cells[i];
      bool inside = true;
      for (unsigned k = 0; k < 4; ++k) {
        auto a = c.corners[k], e = c.corners[(k + 1) % 4] - a, v = eye - a;
        if (e.x * v.y - e.y * v.x < -1.e-7) {
          inside = false;
          break;
        }
      }
      if (inside)
        return i;
    }
  }
  return none;
}

std::vector<Selection>
SpatialIndex::select(const Plan &p, Point eye, double altitude,
                     StreamBudget budget,
                     std::span<const Selection> previous) const {
  if (revision != p.revision || !std::isfinite(glm::length(eye)) ||
      !(altitude >= 0. && std::isfinite(altitude)) ||
      !(budget.districtRadius >= budget.neighborhoodRadius &&
        budget.neighborhoodRadius >= budget.buildingRadius &&
        budget.buildingRadius > 0. && std::isfinite(budget.districtRadius)))
    throw std::invalid_argument("invalid metropolitan cover query");
  // Hysteresis is a camera decision only, never an input to generation.
  double keep = previous.empty() ? 1. : 1.085;
  if (!budget.pages || altitude > budget.districtRadius * keep)
    return {};
  std::map<unsigned, Selection> last;
  for (auto s : previous)
    last.emplace(s.cell, s);
  using Candidate = std::tuple<double, bool, unsigned, double>;
  std::vector<Candidate> order;
  for (auto &chunk : chunks) {
    if (glm::distance(eye, glm::clamp(eye, chunk.minimum, chunk.maximum)) >
        budget.districtRadius * keep)
      continue;
    for (auto i : chunk.cells) {
      auto &c = p.cells[i];
      const bool vegetationOnly =
          !c.built() && c.pattern != Pattern::Farmland && streets[i].empty();
      if (vegetationOnly && c.canopy < .04f && !banks[i])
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
      bool retain = last.contains(i);
      // Forest silhouettes start at the neighborhood level. The diffuse
      // cover in the permanent surface already represents distant stands.
      if (vegetationOnly &&
          d > budget.neighborhoodRadius * (retain ? 1.13 : 1.))
        continue;
      if (d <= budget.districtRadius * (retain ? keep : 1.))
        // Keep a closer street, building or field ahead of a retained bank.
        order.emplace_back(d * (retain && !banks[i] ? .965 : 1.), banks[i], i,
                           d);
    }
  }
  std::ranges::sort(order);
  std::vector<Selection> result;
  result.reserve(std::min<size_t>(order.size(), budget.pages));
  auto snapped = glm::round(eye / 64.) * 64.;
  for (auto [priority, bank, i, distance] : order) {
    if (result.size() >= budget.pages)
      break;
    auto prev = last.find(i);
    auto lod = prev == last.end() ? Lod::Metropolitan : prev->second.lod;
    if (distance <=
            budget.buildingRadius * (lod == Lod::Building ? 1.18 : 1.) &&
        budget.facades) {
      --budget.facades;
      auto focus = snapped;
      if (lod == Lod::Building && glm::distance(prev->second.focus, eye) < 53.)
        focus = prev->second.focus;
      result.push_back({i, Lod::Building, focus});
    } else
      result.push_back(
          {i, distance <= budget.neighborhoodRadius *
                              (lod >= Lod::Neighborhood ? 1.13 : 1.)
                  ? Lod::Neighborhood
                  : Lod::District});
  }
  return result;
}
void Transition::begin(Id next) {
  if (active())
    throw std::logic_error("transition still in flight");
  if (current == next)
    return;
  previous = current;
  current = next;
  elapsed = 0.;
}
void Transition::advance(double seconds, Id desired) {
  if (!(seconds >= 0. && std::isfinite(seconds)))
    throw std::invalid_argument("invalid transition interval");
  if (!active() || !seconds)
    return;
  double increment = std::min(seconds, .05) / .46;
  elapsed += desired == previous ? -increment : increment;
  if (elapsed <= 0. || elapsed >= 1.) {
    if (elapsed <= 0.)
      current = previous;
    previous = 0;
    elapsed = 1.;
  }
}
float Transition::weight() const {
  return float(elapsed * elapsed * (3. - 2. * elapsed));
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
