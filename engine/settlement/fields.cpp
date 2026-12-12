#include "engine/settlement/fields.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg::city {
namespace {
constexpr unsigned stride = 6;
constexpr double pitch = stride * Grid::pitch;
struct Patch {
  bool occupied{};
  double fertility{}, groundwater{}, slope{};
};

// A candidate includes whole survey triangles, so testing all their vertices
// enforces the same terrain constraints at interpolated points.
bool assess(Patch &p, const Grid &grid, unsigned first) {
  for (unsigned y = 0; y <= stride; ++y)
    for (unsigned x = 0; x <= stride; ++x) {
      auto &g = grid.at(first + y * grid.side() + x);
      if (g.water > .1 || g.river >= .5 || g.flood >= .6 || g.slope > .12 ||
          g.soil < .2 || g.rock > .25)
        return false;
      p.slope = std::max(p.slope, g.slope);
      p.groundwater += std::clamp(1. - g.groundwater / 8., 0., 1.);
      p.fertility += g.soil * (1. - .5 * g.flood);
    }
  constexpr double samples = (stride + 1) * (stride + 1);
  p.fertility /= samples;
  p.groundwater /= samples;
  return true;
}

void plant(Field &result, const Patch &land, const Farming &farm) {
  // Daily design depths (mm) in Crop order. One mm applied to one m²
  // needs one litre. Limit external draw by available regional water.
  constexpr Blend demand{3., 5., 4., 2.5};
  const double stored = farm.water * (1.5 + 3. * land.groundwater);
  for (unsigned i = 0; i < demand.size(); ++i) {
    const double deficit = std::max(0., demand[i] - stored);
    if (deficit > 6. * farm.water ||
        (Crop(i) == Crop::Rice && land.slope > .045))
      continue;
    const double score = farm.crops[i] * land.fertility *
                         (1. - 4. * land.slope) * (1. - .1 * deficit);
    if (score > result.suitability) {
      result.crop = Crop(i);
      result.suitability = score;
      result.irrigation = result.area * deficit;
    }
  }
}
} // namespace

std::vector<Field> cultivate(const Layout &layout, const Grid &grid,
                             const Graph &graph,
                             std::span<const Parcel> parcels,
                             const Farming &farm) {
  auto unit = [](double x) { return x >= 0 && x <= 1; };
  if (!unit(farm.share) || !unit(farm.water) ||
      !std::ranges::all_of(farm.crops, unit))
    throw std::invalid_argument("invalid farming profile");
  if (!farm.share || !farm.water || !std::ranges::max(farm.crops))
    return {};

  const unsigned n = (grid.side() - 1) / stride;
  std::vector<Patch> patches(n * n);
  // Conservative bounding boxes include junction sight lines, unbuilt
  // lots and the full width of every segment of a bent road.
  auto reserve = [&](std::span<const Point> shape, double extra = 0.) {
    if (shape.empty())
      return;
    if (!(extra >= 0 && std::isfinite(extra)))
      throw std::invalid_argument("invalid road width");
    auto lo = shape.front(), hi = lo;
    for (Point p : shape) {
      if (!(std::isfinite(p.x) && std::isfinite(p.y)))
        throw std::invalid_argument("invalid land reservation");
      lo = glm::min(lo, p);
      hi = glm::max(hi, p);
    }
    auto index = [&](double x) {
      return unsigned(std::clamp((x + grid.extent()) / pitch, 0., double(n)));
    };
    for (unsigned y = index(lo.y - extra); y < n && y <= index(hi.y + extra);
         ++y)
      for (unsigned x = index(lo.x - extra); x < n && x <= index(hi.x + extra);
           ++x)
        patches[y * n + x].occupied = true;
  };
  for (auto &p : parcels)
    reserve(p.boundary);
  for (auto &edge : graph.edges)
    for (unsigned j = 1; j < edge.line.size(); ++j)
      reserve({&edge.line[j - 1], 2}, edge.width * .5);
  for (auto &j : graph.intersections) {
    reserve(j.boundary);
    reserve(j.exclusion);
  }

  double available = 0;
  const double half = layout.rings * layout.spacing;
  const Point cross{-layout.axis.y, layout.axis.x};
  const double margin = pitch * std::sqrt(.5);
  auto first = [&](unsigned k) {
    return stride * (k % n + (k / n) * grid.side());
  };
  for (unsigned k = 0; k < patches.size(); ++k) {
    auto &patch = patches[k];
    if (patch.occupied)
      continue;
    const Point center = grid.point(first(k)) + pitch * .5;
    const bool core = std::abs(glm::dot(center, layout.axis)) <
                          half * layout.aspect + margin &&
                      std::abs(glm::dot(center, cross)) < half + margin;
    patch.occupied = core || !assess(patch, grid, first(k));
    if (!patch.occupied)
      available += pitch * pitch;
  }

  // Favor strips along the flatter survey axis, limiting the cross-slope
  // dimension as grade increases. Break equal-area ties by width.
  std::vector<Field> fields;
  for (unsigned k = 0; k < patches.size(); ++k) {
    if (patches[k].occupied)
      continue;
    auto at = [&](unsigned offset) {
      return grid.at(first(k) + offset).height;
    };
    const bool east = std::abs(at(stride) - at(0)) <
                      std::abs(at(stride * grid.side()) - at(0));
    const unsigned across = patches[k].slope > .075 ? 2 : 3;
    const unsigned rows = std::min(east ? across : 6u, n - k / n);
    unsigned width = 0, height = 0;
    unsigned limit = std::min(east ? 6u : across, n - k % n);
    for (unsigned y = 0; y < rows && limit; ++y) {
      for (unsigned x = 0; x < limit; ++x)
        if (patches[k + y * n + x].occupied)
          limit = x;
      if (limit * (y + 1) > width * height) {
        width = limit;
        height = y + 1;
      }
    }
    Patch land;
    for (unsigned y = 0; y < height; ++y)
      for (unsigned x = 0; x < width; ++x) {
        auto &p = patches[k + y * n + x];
        p.occupied = true;
        land.fertility += p.fertility;
        land.groundwater += p.groundwater;
        land.slope = std::max(land.slope, p.slope);
      }
    land.fertility /= width * height;
    land.groundwater /= width * height;
    const Point origin = grid.point(first(k));
    const Point lo = origin + Grid::pitch;
    const Point hi = origin + Point(width, height) * pitch - Grid::pitch;
    Field f;
    f.id = derive(layout.id, 500, first(k));
    f.area = (hi.x - lo.x) * (hi.y - lo.y);
    plant(f, land, farm);
    if (f.suitability > 0) {
      f.boundary = {lo, {hi.x, lo.y}, hi, {lo.x, hi.y}};
      fields.push_back(std::move(f));
    }
  }
  std::ranges::sort(fields, [](auto &a, auto &b) {
    if (a.suitability != b.suitability)
      return a.suitability > b.suitability;
    return a.id < b.id;
  });
  double remaining = available * farm.share;
  std::vector<Field> selected;
  for (auto &f : fields)
    if (f.area <= remaining) {
      remaining -= f.area;
      selected.push_back(std::move(f));
    }
  return selected;
}
} // namespace omg::city
