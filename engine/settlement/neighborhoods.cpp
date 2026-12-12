#include "engine/settlement/model.hpp"
#include <algorithm>
#include <numeric>

namespace omg::city {
namespace {
struct Profile {
  Point center{};
  double access{}, risk{}, slope{}, minimum{1.e9}, maximum{-1.e9}, channel{};
  bool arterial{}, collector{};
};

Profile profile(const Graph &graph, const Block &block, const Survey &survey) {
  Profile t;
  // Length weighting avoids treating every bend in a road as a new destination.
  for (auto i : block.edges) {
    const auto &e = graph.edges[i];
    t.arterial |= e.road == Road::Arterial;
    t.collector |= e.road == Road::Collector;
    for (size_t j = 1; j < e.line.size(); ++j) {
      auto a = e.line[j - 1], b = e.line[j];
      double weight = glm::length(b - a) / block.perimeter;
      t.center += (a + b) * (.5 * weight);
      t.access += weight * (e.road == Road::Arterial    ? 1.
                            : e.road == Road::Collector ? .72
                                                        : .12);
    }
  }
  for (auto p : block.boundary) {
    auto g = survey(glm::mix(p, t.center, .24));
    t.risk = std::max(t.risk, g.flood);
    t.slope += g.slope / block.boundary.size();
    t.minimum = std::min(t.minimum, g.height);
    t.maximum = std::max(t.maximum, g.height);
    t.channel = std::max(t.channel, g.river);
  }
  return t;
}
// A road at the settlement edge may serve both sides even when there
// is no closing street behind it. Keep a single real frontage, never
// insert synthetic edges into the street or utility graph.
void outsideLots(const Layout &layout, const Graph &graph, Blocks &blocks,
                 const Survey &survey) {
  if (layout.boundary.size() != 4 || blocks.blocks.empty())
    return;
  std::vector<unsigned> order(graph.edges.size());
  std::iota(order.begin(), order.end(), 0);
  std::ranges::sort(order, {}, [&](unsigned i) { return graph.edges[i].id; });
  auto normal = [](Point v) { return glm::normalize(Point(-v.y, v.x)); };
  for (unsigned i : order) {
    auto &edge = graph.edges[i];
    if (edge.line.size() != 2 || edge.road == Road::Path ||
        edge.road == Road::Highway)
      continue;
    auto a = edge.line.front(), b = edge.line.back(), mid = (a + b) * .5;
    double length = glm::distance(a, b);
    if (length < 47. || glm::length(mid) < layout.spacing * layout.rings * .64)
      continue;
    if (glm::dot(normal(b - a), mid) < 0.)
      std::swap(a, b);
    auto v = normal(b - a);
    // The survey boundary is the oriented planning rectangle. The full
    // strip must be inside all four of its supporting half-planes.
    double depth = 36.;
    for (size_t k = 0; k < layout.boundary.size(); ++k) {
      auto p = layout.boundary[k], n = normal(layout.boundary[(k + 1) % 4] - p);
      double slack = std::min(glm::dot(a - p, n), glm::dot(b - p, n));
      if (slack < 0.)
        depth = 0.;
      else if (glm::dot(v, n) < -1e-8)
        depth = std::min(depth, slack / -glm::dot(v, n));
    }
    if (depth < 23.)
      continue;
    Polygon strip{a, b, b + v * depth, a + v * depth};
    // A supporting line is sufficient even for concave neighbours. When
    // separation is uncertain leave the frontage open, including near
    // previously accepted strips. Stable edge IDs resolve competition.
    auto overlaps = [&](auto &other) {
      for (unsigned k = 0; k < 4; ++k) {
        auto n = normal(strip[(k + 1) % 4] - strip[k]);
        if (std::ranges::all_of(other.boundary, [&](Point q) {
              return glm::dot(q - strip[k], n) <= 1.e-7;
            }))
          return false;
      }
      return true;
    };
    if (std::ranges::any_of(blocks.blocks, overlaps))
      continue;
    auto ground = survey(mid + v * (.6 * depth));
    if (ground.water >= .5 || ground.river >= .5 || ground.flood >= .8 ||
        ground.slope > .13)
      continue;
    Form form = ground.height < 6.5 || ground.slope > .045 ? Form::Park
                : layout.kind == Kind::Village             ? Form::Standard
                                                           : Form::Housing;
    Zone zone = form == Form::Park ? Zone::Public : Zone::Residential;
    double intensity =
        std::clamp(.35 - .4 * ground.flood - 2. * ground.slope, .08, .35);
    blocks.blocks.push_back({derive(edge.id, 204),
                             std::move(strip),
                             length * depth,
                             2 * (length + depth),
                             zone,
                             {i},
                             form,
                             intensity,
                             true});
  }
}
} // namespace

// Plan the whole neighbourhood before projecting a single streaming request.
// A district is a land-use preference. Frontages can still serve another use.
void planNeighborhoods(const Layout &layout, const Graph &graph, Blocks &blocks,
                       const Survey &survey) {
  bool urban = layout.kind == Kind::Urban || layout.kind == Kind::Town ||
               layout.kind == Kind::Commercial;
  double reach = layout.rings * layout.spacing;
  std::vector<Point> parks;
  for (auto &d : layout.districts)
    if (d.zone == Zone::Public && urban)
      parks.push_back(d.center);
  std::vector<Profile> profiles;
  for (auto &block : blocks.blocks) {
    const auto &t = profiles.emplace_back(profile(graph, block, survey));
    auto centrality =
        std::clamp(1. - glm::length(t.center) / (reach * 1.45), 0., 1.);
    block.intensity = std::clamp(.2 + .58 * centrality + .84 * t.access -
                                     .42 * t.risk - 2. * t.slope,
                                 .08, 1.);
    auto g = survey(t.center);
    if (t.channel >= .5 || g.river >= .5 || g.water >= .5 || g.flood >= .78)
      block.form = Form::Park;
    else if (layout.kind == Kind::Coastal || (urban && t.minimum < 6.5))
      block.form = Form::Waterfront;
    else if (layout.kind == Kind::Mountain ||
             (urban && (t.slope > .042 || t.maximum - t.minimum > 5.8)))
      block.form = Form::Hillside;
    else if (!urban)
      block.form = Form::Standard;
    else if (block.zone == Zone::Mixed)
      block.form = Form::OldTown;
    else if (block.zone == Zone::Public && t.collector && block.area < 7000)
      block.form = Form::Civic;
    else if (block.area > 5400 && block.intensity > .32 &&
             (g.stability > .55 ||
              (g.stability > .42 && g.groundwater > 4.5)) &&
             g.groundwater > 1.5)
      block.form = Form::Tower;
    else if (block.zone == Zone::Commercial && (t.arterial || t.collector))
      block.form = Form::Boulevard;
    else
      block.form = Form::Housing;
  }
  // Space public gardens around the civic centre and the residential catchment.
  // Prefer walkable frontages, wetter land and moderate, usable block sizes.
  if (blocks.blocks.size() < 6)
    parks.clear();
  if (blocks.blocks.size() >= 6 && layout.rings >= 3 && urban)
    for (auto &d : layout.districts)
      if (d.zone == Zone::Residential || d.zone == Zone::Mixed)
        parks.push_back(d.center);
  for (Point p : parks) {
    Block *choice = nullptr;
    double best = std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < profiles.size(); ++i) {
      auto &b = blocks.blocks[i];
      auto &t = profiles[i];
      if (b.form == Form::Park || t.arterial || b.area < 1450 || t.slope > .1)
        continue;
      double score = glm::distance(t.center, p) / reach +
                     .18 * std::abs(std::log(b.area / 4000.)) - .24 * t.risk -
                     .09 * t.collector;
      if (score < best) {
        best = score;
        choice = &b;
      }
    }
    if (choice && best < .65) {
      choice->form = Form::Park;
      choice->zone = Zone::Public;
    }
  }
  if (urban || layout.kind == Kind::Village)
    outsideLots(layout, graph, blocks, survey);
}
} // namespace omg::city
