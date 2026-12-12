#include "engine/settlement/fields.hpp"
#include "engine/settlement/agronomy.hpp"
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
  bool extended = std::ranges::max(farm.suitability) > 0.;
  const double stored =
      farm.water * (1.5 + 3. * land.groundwater) +
      (extended ? std::min(farm.rain, .5 * dailyWater(Crop::Rice)) : 0.);
  double total = 0;
  // Weighted reservoir sampling uses field identity only to resolve viable
  // alternatives. Water and slope vetoes happen before a crop can compete.
  for (unsigned i = 0;
       i < (extended ? farm.suitability.size() : farm.crops.size()); ++i) {
    const double deficit = std::max(0., dailyWater(Crop(i)) - stored);
    if (deficit > 6. * farm.water ||
        (Crop(i) == Crop::Rice && land.slope > .045))
      continue;
    if (extended && land.slope > needs(Crop(i)).slope)
      continue;
    const double fit = extended ? farm.suitability[i] : farm.crops[i];
    const double relief = (Crop(i) == Crop::Timber || Crop(i) == Crop::Tea ||
                           Crop(i) == Crop::Forage)
                              ? 1. + 4. * land.slope
                              : 1. - 4. * land.slope;
    const double score = fit * land.fertility * relief * (1. - .1 * deficit);
    if (score <= 0)
      continue;
    if (extended) {
      if (fit < .22 * std::ranges::max(farm.suitability))
        continue;
      const double weight = score * score * score;
      total += weight;
      if ((derive(result.id, 519, i) >> 11) * 0x1p-53 * total >= weight)
        continue;
    } else if (score <= result.suitability)
      continue;
    {
      result.crop = Crop(i);
      result.suitability = std::min(score, 1.);
      result.irrigation = result.area * deficit;
    }
  }
}
} // namespace

std::vector<Field> cultivate(const Layout &layout, const Grid &grid,
                             const Graph &graph,
                             std::span<const Parcel> parcels,
                             const Farming &farm,
                             std::span<const Block> blocks) {
  auto unit = [](double x) { return x >= 0 && x <= 1; };
  if (!unit(farm.share) || !unit(farm.water) ||
      !std::ranges::all_of(farm.crops, unit) ||
      !std::ranges::all_of(farm.suitability, unit))
    throw std::invalid_argument("invalid farming profile");
  if (!farm.share || !farm.water ||
      (!std::ranges::max(farm.crops) && !std::ranges::max(farm.suitability)))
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
  for (auto &b : blocks) {
    double pad = b.zone == Zone::Industrial ? 35.
                 : b.form == Form::Tower    ? 32.
                                            : 0.;
    reserve(b.boundary, pad);
  }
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
    patch.occupied =
        (!farm.independent && core) || !assess(patch, grid, first(k));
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
    f.boundary = {lo, {hi.x, lo.y}, hi, {lo.x, hi.y}};
    if (std::ranges::max(farm.suitability) > 0.) {
      // Clip a graded headland against the estimated contour. Keep the
      // entire convex parcel inside previously accepted survey triangles.
      auto m = (lo + hi) * .5;
      auto dx = Point(2., 0.), dy = Point(0., 2.);
      Point gradient{grid(m + dx).height - grid(m - dx).height,
                     grid(m + dy).height - grid(m - dy).height};
      if (glm::length(gradient) > .018) {
        auto normal = glm::normalize(gradient);
        double range = glm::dot(glm::abs(normal), hi - lo) * .5;
        f.terrace = land.slope > .055;
        double band =
            std::min(range * .84,
                     f.terrace ? .55 / (glm::length(gradient) * .25) : range);
        for (double sign : {1., -1.}) {
          Polygon clipped;
          auto prev = f.boundary.back();
          auto dist = [&](Point p) {
            return sign * glm::dot(p - m, normal) - band;
          };
          for (auto curr : f.boundary) {
            double a = dist(prev), b = dist(curr);
            if ((a > 0) != (b > 0))
              clipped.push_back(glm::mix(prev, curr, a / (a - b)));
            if (b <= 0)
              clipped.push_back(curr);
            prev = curr;
          }
          f.boundary = std::move(clipped);
        }
        f.area = 0;
        auto prev = f.boundary.back() - m;
        for (auto q : f.boundary) {
          auto r = q - m;
          f.area += .5 * (prev.x * r.y - prev.y * r.x);
          prev = r;
        }
        if (f.area < 38)
          continue;
      }
    }
    plant(f, land, farm);
    if (f.suitability > 0) {
      f.practice = f.crop == Crop::Rice        ? Practice::Paddy
                   : f.crop == Crop::Tea       ? Practice::Tea
                   : f.crop == Crop::Fruit     ? Practice::Orchard
                   : f.crop == Crop::Sugarcane ? Practice::Plantation
                   : f.crop == Crop::Timber    ? Practice::Forestry
                   : f.crop == Crop::Vegetables && land.slope < .04
                       ? Practice::Greenhouse
                   : f.crop == Crop::Forage
                       ? (f.area > 900 ? Practice::Ranch : Practice::Pasture)
                   : f.irrigation > 0 ? Practice::Irrigated
                                      : Practice::Dryland;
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
