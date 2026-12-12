#include "engine/settlement/metro/stages.hpp"
#include <algorithm>
#include <cmath>

namespace omg::city::metro {
namespace {
// Rank remaining land by its ability to support a stand. Neither a published
// woodland area nor a future development reserve can create suitable soil.
float habitat(const Features &f, const Neighborhood &c) {
  if ((c.pattern != Pattern::Natural && c.pattern != Pattern::Outside) ||
      (c.terrain != GroundType::Land && c.terrain != GroundType::Mountain) ||
      c.frozenSoil || c.elevation < 6. || c.incision >= .9625)
    return 0.f;
  double kelvin = f.temperature - .0065 * (c.elevation - f.elevation);
  double growing = glm::smoothstep(266., 285., kelvin) *
                   (1. - glm::smoothstep(306., 319., kelvin));
  double moisture = glm::smoothstep(.04, .65, f.moisture + .16 * c.incision);
  double rooting = glm::smoothstep(.025, .52, c.soil);
  double scrub = glm::smoothstep(.01f, .68f, c.vegetation);
  return float(growing * (.2 + .8 * moisture) * (.35 + .65 * rooting) *
               (.38 + .62 * scrub));
}

// Exchange cover with the surrounding terraces. Never let iteration order
// affect the stand or use the jurisdiction as a reflecting boundary.
void diffuse(const Plan &p, std::vector<float> &field, unsigned passes) {
  std::vector<float> next(field.size());
  while (passes--) {
    for (unsigned i = 0; i < field.size(); ++i) {
      float sum = 4.f * field[i];
      for (unsigned side = 0; side < 4; ++side) {
        auto other = p.neighbor(i, side);
        sum += field[other == none ? i : other];
      }
      next[i] = .125f * sum;
    }
    field.swap(next);
  }
}
} // namespace

void woodland(Plan &p) {
  const auto &region = p.region.features;
  auto count = p.cells.size();
  std::vector<float> quality(count), score(count);
  double potential = 0.;
  for (unsigned i = 0; i < count; ++i) {
    const auto &c = p.cells[i];
    float q = habitat(region, c);
    quality[i] = q;
    if (!q)
      continue;
    // Prefer stable, well-drained shoulders and keep valley bottoms open.
    float bench = glm::smoothstep(-.72f, .74f, c.position);
    float terrain = .21f * bench + .14f * c.relief +
                    .10f * glm::smoothstep(.004f, .045f, float(c.slope));
    score[i] = q * (.56f + terrain) * (c.development ? .77f : 1.f);
    if (c.pattern == Pattern::Natural)
      potential += c.area * q * (.34 + .48 * region.vegetation + .24 * terrain);
  }
  diffuse(p, score, 2);
  std::vector<std::pair<float, unsigned>> candidates;
  for (unsigned i = 0; i < count; ++i)
    if (quality[i] > .08f && p.cells[i].pattern == Pattern::Natural)
      candidates.emplace_back(-score[i], i);
  std::ranges::sort(candidates);

  double target = p.budget.rural.woodland * 1.e6;
  double remaining = target > 0. ? target : potential;
  float threshold = .46f;
  for (auto [rank, i] : candidates) {
    auto &c = p.cells[i];
    threshold = -rank;
    if (remaining < .5 * c.area)
      break;
    c.rural = RuralUse::Woodland;
    remaining -= c.area;
  }

  // Tree cover, unlike cadastral use, is continuous. Continue the same
  // response outside the survey, without claiming extra woodland area.
  for (unsigned i = 0; i < count; ++i) {
    float stand = glm::smoothstep(threshold - .12f, threshold + .1f, score[i]);
    score[i] = (.5f + .5f * quality[i]) * stand * (quality[i] > 0.f);
  }
  diffuse(p, score, 3);
  for (unsigned i = 0; i < count; ++i)
    p.cells[i].canopy = score[i] * glm::smoothstep(0.f, .18f, quality[i]);
}
} // namespace omg::city::metro
