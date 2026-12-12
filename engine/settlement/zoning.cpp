#include "engine/settlement/zoning.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace omg::city {
Compatibility::Compatibility() {
  for (auto use : {Land::Urban, Land::Suburban, Land::Rural, Land::Civic,
                   Land::Agriculture})
    set(Land::Industrial, use, 25.);
  set(Land::Industrial, Land::Commercial, 12.);
  set(Land::Industrial, Land::Protected, 45.);
  set(Land::Industrial, Land::Water, 60.);
  set(Land::Urban, Land::Agriculture, 32.);
}
void Compatibility::set(Land a, Land b, double metres) {
  if (!(metres >= 0 && std::isfinite(metres)))
    throw std::invalid_argument("invalid zoning buffer");
  separation.at(unsigned(a)).at(unsigned(b)) =
      separation.at(unsigned(b)).at(unsigned(a)) = metres;
}
double Compatibility::distance(Land a, Land b) const {
  return separation.at(unsigned(a)).at(unsigned(b));
}
namespace {
double cross(Point a, Point b) { return a.x * b.y - a.y * b.x; }
bool contains(const Polygon &p, Point v) {
  bool in = false;
  for (size_t i = 0; i < p.size(); ++i) {
    auto a = p[i], b = p[(i + 1) % p.size()];
    if ((a.y > v.y) != (b.y > v.y) &&
        v.x < a.x + (b.x - a.x) * (v.y - a.y) / (b.y - a.y))
      in = !in;
  }
  return in;
}
double gap(Point v, Point a, Point b) {
  auto d = b - a;
  auto len = glm::dot(d, d);
  auto t = len ? std::clamp(glm::dot(v - a, d) / len, 0., 1.) : 0.;
  return glm::length(v - a - t * d);
}
} // namespace
double separation(const Polygon &a, const Polygon &b) {
  if (a.size() < 3 || b.size() < 3)
    throw std::invalid_argument("invalid zone polygon");
  if (contains(a, b.front()) || contains(b, a.front()))
    return 0;
  double result = std::numeric_limits<double>::infinity();
  for (size_t i = 0; i < a.size(); ++i) {
    auto p = a[i], q = a[(i + 1) % a.size()];
    for (size_t j = 0; j < b.size(); ++j) {
      auto r = b[j], s = b[(j + 1) % b.size()];
      if (cross(q - p, r - p) * cross(q - p, s - p) < 0 &&
          cross(s - r, p - r) * cross(s - r, q - r) < 0)
        return 0;
      result = std::min({result, gap(r, p, q), gap(p, r, s)});
    }
  }
  return result;
}
namespace {
struct SiteInfo {
  Block *block;
  LocalZone z;
  Point center{};
  double rim{}, noise{}, risk{}, river{}, slope{}, water{}, vegetation{},
      minimum{1.e20};
  bool freight{}, arterial{}, heavy{};
  void assign(Land use, Zone zone, Form form, std::string_view subtype,
              std::string_view reason) {
    block->zone = zone;
    block->form = form;
    z.use = use;
    z.subtype = subtype;
    z.reason = reason;
  }
  void park(std::string_view type, std::string_view reason) {
    assign(Land::Green, Zone::Public, Form::Park, type, reason);
  }
  bool home() const {
    return z.use == Land::Urban || z.use == Land::Suburban ||
           z.use == Land::Rural;
  }
};
SiteInfo inspect(Block &b, const Layout &l, const Graph &graph,
                 const Survey &survey, const Designation &d) {
  SiteInfo t{&b,
             {derive(b.id, 719, d.parent), b.id, d.parent, Land::Urban, "",
              b.boundary, b.area, ""}};
  if (b.boundary.size() < 3 || !(b.area > 0))
    throw std::invalid_argument("invalid zoning block");
  t.center = std::accumulate(b.boundary.begin(), b.boundary.end(), Point{}) /
             double(b.boundary.size());
  auto lateral = Point{-l.axis.y, l.axis.x};
  auto reach = l.rings * l.spacing;
  t.rim = std::max(std::abs(glm::dot(l.axis, t.center)) / l.aspect,
                   std::abs(glm::dot(lateral, t.center))) /
          reach;
  for (auto edge : b.edges) {
    auto &r = graph.edges.at(edge);
    t.arterial |= r.road == Road::Arterial;
    t.freight |= (r.road == Road::Collector || r.road == Road::Arterial) &&
                 r.width >= 8.;
    t.noise = std::max(t.noise, r.road == Road::Arterial    ? 1.
                                : r.road == Road::Collector ? .6
                                                            : .2);
  }
  auto sample = [&](Point p) {
    auto g = survey(p);
    t.risk = std::max(t.risk, g.flood);
    t.river = std::max(t.river, g.river);
    t.water = std::max(t.water, g.water);
    t.slope = std::max(t.slope, g.slope);
    t.vegetation = std::max(t.vegetation, g.vegetation);
    t.minimum = std::min(t.minimum, g.height);
  };
  sample(t.center);
  for (auto p : b.boundary)
    sample(glm::mix(p, t.center, .2));
  if (t.river >= .5 || t.water >= .5)
    t.assign(Land::Water, Zone::Public, Form::Park, "waterfront greenway",
             "channel exclusion");
  else if (t.risk >= .78 || t.slope > .17 || d.demand.protection >= .98)
    t.assign(Land::Protected, Zone::Public, Form::Park, "ecological corridor",
             "flood, slope or habitat exclusion");
  else if (b.form == Form::Park || (l.rings >= 3 && t.minimum < 5.8))
    t.park(t.minimum < 6.5 ? "waterfront greenway"
           : t.slope > .04 ? "ecological corridor"
           : b.area < 2200 ? "pocket park"
                           : "community park",
           "walkable public garden");
  else if (t.rim >= .82 || b.openFrontage || d.demand.urban < .25) {
    b.intensity = std::min(b.intensity, .34);
    bool rural = l.kind == Kind::Village || l.kind == Kind::Farm ||
                 l.kind == Kind::Mountain;
    auto form = t.slope > .045    ? Form::Hillside
                : t.minimum < 6.5 ? Form::Waterfront
                                  : Form::Housing;
    t.assign(rural ? Land::Rural : Land::Suburban, Zone::Residential, form,
             rural ? "agricultural village" : "suburban residential",
             "low density fringe");
  } else {
    bool high =
        (b.form == Form::Tower ||
         (d.demand.urban > .68 && (t.freight || t.rim < .46) && b.area > 3250 &&
          t.slope < .048 && t.risk < .4 && t.minimum > 6.5)) &&
        d.demand.urban > .42 && t.rim < .72;
    bool mixed = b.form == Form::OldTown && d.commerce > .04 && t.rim < .7;
    auto form = high              ? Form::Tower
                : mixed           ? Form::OldTown
                : t.slope > .045  ? Form::Hillside
                : t.minimum < 6.5 ? Form::Waterfront
                                  : Form::Housing;
    t.assign(Land::Urban, mixed ? Zone::Mixed : Zone::Residential, form,
             high               ? "high-density residential"
             : mixed            ? "mixed residential"
             : t.slope > .045   ? "low-density residential"
             : b.intensity > .6 ? "residential community"
             : b.intensity < .3 ? "traditional residential"
                                : "medium-density residential",
             "terrain, density and frontage");
  }
  return t;
}
} // namespace
std::vector<LocalZone> zoneBlocks(const Layout &layout, const Graph &graph,
                                  Blocks &blocks, const Survey &survey,
                                  const Designation &d,
                                  const Compatibility &matrix) {
  if (!(matrix.heavyMultiplier >= 1 && matrix.downwindMultiplier >= 1 &&
        layout.spacing > 0 && layout.rings && layout.aspect > 0))
    throw std::invalid_argument("invalid zoning parameters");
  std::vector<SiteInfo> sites;
  for (auto &b : blocks.blocks)
    sites.push_back(inspect(b, layout, graph, survey, d));
  std::ranges::sort(sites, {}, [](auto &s) { return s.z.block; });
  double total = 0;
  for (auto &s : sites)
    total += s.z.area;
  auto amount = [&](Land land) {
    double area = 0;
    for (auto &s : sites)
      if (s.z.use == land)
        area += s.z.area;
    return area;
  };
  auto homes = [&] { return std::ranges::count_if(sites, &SiteInfo::home); };
  auto distance = [&](const SiteInfo &s, const SiteInfo &other, Land use) {
    auto m = matrix.distance(Land::Industrial, use);
    if (s.heavy)
      m *= matrix.heavyMultiplier;
    if (glm::dot(layout.wind, other.center - s.center) > 0)
      m *= matrix.downwindMultiplier;
    return m;
  };
  // One contiguous park on the freight grid. A heavy source requires both
  // additional utilities and room for an enlarged downwind pollution buffer.
  if (sites.size() >= 9 && d.energy > .2 && d.water > .18 &&
      d.accessibility > .22) {
    // Retain inhabited blocks even when the requested setback is larger
    // than the entire local site. A park can remain unallocated.
    std::vector<SiteInfo *> available;
    for (auto &s : sites)
      if (s.home())
        available.push_back(&s);
    while (amount(Land::Industrial) < total * d.industry &&
           available.size() > 4) {
      SiteInfo *best = nullptr;
      double score = -1.e10;
      for (auto &s : sites) {
        if (!s.home() || !s.freight || s.block->openFrontage ||
            s.z.area < 2250 || s.rim < .4 || s.slope > .086 || s.risk >= .45 ||
            s.river > .3 || s.water > .15)
          continue;
        s.heavy = d.energy > .65 && d.water > .55 && d.industry > .16 &&
                  s.z.area > 5800;
        bool adjacent = false, safe = true;
        for (auto &t : sites) {
          if (t.z.use == Land::Industrial) {
            for (auto index : t.block->edges)
              if (std::ranges::contains(s.block->edges, index))
                adjacent = true;
          }
          if ((t.z.use == Land::Protected || t.z.use == Land::Water) &&
              separation(s.z.boundary, t.z.boundary) < distance(s, t, t.z.use))
            safe = false;
        }
        if (!safe || (!adjacent && amount(Land::Industrial) > 0))
          continue;
        auto value = .7 * s.rim + .4 * s.noise +
                     .3 * glm::dot(s.center, layout.wind) /
                         (layout.spacing * layout.rings) -
                     s.risk - 2 * s.slope + .00004 * s.z.area;
        if (value <= score)
          continue;
        unsigned remaining = 0;
        for (auto *t : available)
          if (t != &s &&
              separation(s.z.boundary, t->z.boundary) >=
                  distance(s, *t, t->z.use) &&
              ++remaining == 3)
            break;
        if (remaining == 3) {
          best = &s;
          score = value;
        }
      }
      if (!best)
        break;
      auto &s = *best;
      std::erase_if(available, [&](auto *t) {
        return t == &s || separation(t->z.boundary, s.z.boundary) <
                              distance(s, *t, t->z.use);
      });
      s.assign(Land::Industrial, Zone::Industrial, Form::Standard,
               s.heavy                         ? "heavy industry"
               : s.arterial && s.z.area > 7500 ? "logistics park"
               : s.z.area >= 3700              ? "manufacturing park"
               : s.arterial                    ? "warehouse district"
               : s.z.area > 2900               ? "light industry"
                                               : "industrial support",
               "freight frontage, loading space, energy and water");
    }
  }
  for (auto &s : sites)
    if (s.home()) {
      for (auto &t : sites)
        if (t.z.use == Land::Industrial) {
          double gap = separation(s.z.boundary, t.z.boundary);
          auto m = distance(t, s, s.z.use);
          if (gap < m) {
            s.park("green belt", "freight, noise and pollution buffer");
            s.z.buffer = m;
            s.z.constraint = t.z.id;
            break;
          }
        }
    }
  // Allocate services by access and a municipal area target, always retaining
  // housing. Separate centres arise from arterial/collector accessibility.
  // Flood and channel exclusions are not potential housing. Applying
  // the housing floor to inundated blocks starves waterfront commerce.
  const double developable = total - amount(Land::Water) -
                             amount(Land::Protected) - amount(Land::Green);
  const double residentialFloor = developable * (.11 + .30 * d.demand.housing);
  auto allocate = [&](Land land, double ratio, auto score, auto assign) {
    while (amount(land) < ratio * total && homes() > 2) {
      SiteInfo *best = nullptr;
      double priority = -1.e10;
      for (auto &s : sites)
        if (s.home()) {
          bool safe = true;
          for (auto &t : sites)
            if (&s != &t) {
              double m = t.z.use == Land::Industrial
                             ? distance(t, s, land)
                             : matrix.distance(t.z.use, land);
              if (m > 0 && separation(s.z.boundary, t.z.boundary) < m) {
                safe = false;
                break;
              }
            }
          if (!safe)
            continue;
          // Keep the central, buildable high-density sites for housing.
          // Enforce this only for discretionary quotas, never hazard buffers.
          double homesLeft = amount(Land::Urban) + amount(Land::Suburban) +
                             amount(Land::Rural) - s.z.area;
          if (land == Land::Commercial && homesLeft < residentialFloor)
            continue;
          double weight = score(s) - (s.block->form == Form::Tower ? 2. : 0.);
          if (weight > priority) {
            best = &s;
            priority = weight;
          }
        }
      if (!best)
        break;
      assign(*best);
    }
  };
  if (sites.size() >= 5) {
    allocate(
        Land::Green, d.green,
        [](auto &s) {
          return s.risk + .35 * s.vegetation + 4 * s.slope - .4 * s.noise -
                 .15 * s.rim + (s.minimum < 6.5 ? .75 : 0.);
        },
        [](auto &s) {
          s.park(s.minimum < 6.5      ? "waterfront greenway"
                 : s.slope > .045     ? "ecological corridor"
                 : s.vegetation > .65 ? "urban forest"
                 : s.z.area < 1900    ? "pocket park"
                 : s.rim < .42        ? "central park"
                 : s.rim > .85        ? "neighborhood green space"
                                      : "community park",
                 "public green quota and terrain");
        });
    allocate(
        Land::Civic, d.civic,
        [](auto &s) {
          return .3 * s.noise - s.rim - .4 * s.risk + .00004 * s.z.area;
        },
        [](auto &s) {
          s.assign(Land::Civic, Zone::Public, Form::Civic,
                   s.arterial        ? "public transportation"
                   : s.rim < .3      ? "government"
                   : s.z.area > 8300 ? "sports"
                   : s.z.area > 6200 ? "education"
                   : s.freight       ? "emergency services"
                   : s.rim < .56     ? "culture"
                                     : "healthcare",
                   "local service coverage");
        });
    allocate(
        Land::Commercial, d.commerce,
        [](auto &s) {
          return s.noise - .55 * s.rim - .6 * s.risk + .2 * s.block->intensity;
        },
        [](auto &s) {
          s.assign(Land::Commercial, Zone::Commercial, Form::Boulevard,
                   s.minimum < 6.5                 ? "hospitality district"
                   : s.rim < .32 && s.arterial     ? "central business district"
                   : s.rim < .35                   ? "office district"
                   : s.arterial && s.z.area > 6000 ? "shopping district"
                   : s.arterial                    ? "commercial street"
                   : s.freight                     ? "commercial center"
                                                   : "retail area",
                   "street frontage and access");
        });
  }
  std::vector<LocalZone> out;
  for (auto &s : sites) {
    s.block->plannedZone = s.z.id;
    out.push_back(std::move(s.z));
  }
  return out;
}
} // namespace omg::city
