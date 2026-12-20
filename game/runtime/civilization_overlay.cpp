#include "game/runtime/civilization_overlay.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/renderer/render_world.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace omg::city {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
enum Ink {
  Rim,
  Ivory,
  Coral,
  Gold,
  Sky,
  Mint,
  Violet,
  Lime,
  Wheat,
  Grass,
  Slate,
  Rose,
  Amber,
  Aqua,
  Blue,
  Count
};
// The emissive component keeps the diagnostic key readable on the night side.
const auto palette = [] {
  constexpr std::array<V, Count> rgb{{{.003, .007, .014},
                                      {.98, .94, .79},
                                      {1, .09, .028},
                                      {1, .61, .048},
                                      {.025, .64, 1},
                                      {.02, .98, .58},
                                      {.52, .08, .98},
                                      {.26, 1, .018},
                                      {.76, .54, .095},
                                      {.076, .32, .08},
                                      {.24, .29, .36},
                                      {1, .025, .28},
                                      {.97, .29, .024},
                                      {.03, .42, .45},
                                      {.035, .12, .28}}};
  std::array<Material, Count> out{};
  for (unsigned i = 0; i < Count; ++i) {
    out[i].baseColor = rgb[i];
    out[i].emissive = rgb[i] * (i == Rim ? .16f : .7f);
    out[i].roughness = 1;
  }
  return out;
}();

// A never-requested page and a page retired by the LOD budget both leave
// the global classification intact. Retried jobs can still be Running.
bool active(const GlobalPlan &plan, unsigned i,
            std::span<const RegionProgress> detail) {
  if (i >= detail.size())
    return false;
  const auto &r = detail[i];
  return r.id == plan.regions[i].id && r.stage == Stage::Detail && r.attempts &&
         (r.state == Progress::Running || r.state == Progress::Failed);
}

struct Batch {
  const GlobalPlan &plan;
  double radius, scale, pixel, reach;
  D focus, origin;
  Mesh mesh;
  std::array<std::vector<uint32_t>, Count> groups;

  Batch(const GlobalPlan &p, D up, double altitude)
      : plan(p), radius(p.config.world.radius), scale(altitude),
        pixel(altitude / 650.),
        reach(1.4 * std::sqrt(2. * altitude / (radius + altitude))), focus(up),
        origin(up * radius) {}

  // Aim past the horizon so small movements reuse the same immutable upload.
  bool near(D up, double extent = 0.) const {
    return glm::distance(focus, up) < reach + extent;
  }

  // The proxy shell clears the coarse terrain and chord sag. Below 100 km,
  // follow actual relief, letting mountains occlude distant route segments.
  D lift(D up, double layer) const {
    double base =
        scale < 100000.
            ? planet::sample(plan.config.world, up).height + scale * .045
            : 10500.;
    return up * (radius + base + layer * std::min(pixel, 1500.));
  }

  unsigned vertex(D point, D n) {
    auto east = glm::normalize(
        glm::cross(std::abs(n.y) < .98 ? D{0, 1, 0} : D{1, 0, 0}, n));
    mesh.vertices.push_back(
        {V(point - origin), V(n), V(1), {}, {}, {V(east), 1}});
    return unsigned(mesh.vertices.size() - 1);
  }

  void quad(Ink ink, unsigned a, unsigned b, unsigned c, unsigned d) {
    groups[ink].insert(groups[ink].end(), {a, b, c, a, c, d});
  }

  void point(D up, double size, Ink ink, unsigned sides, double layer,
             bool outline = true) {
    const auto axes = planet::Tangent::at(up).axes;
    D p = lift(up, layer);
    const auto m = vertex(p, up);
    for (unsigned k = 0; k < sides; ++k) {
      double a = 2. * std::numbers::pi * k / sides;
      D offset = (axes[0] * std::cos(a) + axes[1] * std::sin(a)) * pixel * size;
      auto j = vertex(p + offset, up);
      if (outline)
        vertex(p + offset * 1.3, up);
      auto next = (k + 1 == sides) ? m + 1 : j + (outline ? 2 : 1);
      groups[ink].insert(groups[ink].end(), {m, j, next});
      if (outline)
        quad(Rim, j, j + 1, next + 1, next);
    }
  }

  // At regional scale, outline the reserved service footprint at its true
  // radius, independent of the screen-space size of the population symbol.
  void boundary(const Place &p, Ink ink) {
    if (p.radius < 9. * pixel)
      return;
    auto basis = planet::Tangent::at(p.up).axes;
    unsigned segments = std::clamp(unsigned(p.radius / pixel * .4), 24u, 128u);
    for (unsigned k = 0; k <= segments; ++k) {
      double a = 2. * std::numbers::pi * k / segments;
      D dir = basis[0] * std::cos(a) + basis[1] * std::sin(a);
      D pointUp = p.up * std::cos(p.radius / radius) +
                  dir * std::sin(p.radius / radius);
      D center = lift(pointUp, .75);
      auto j = vertex(center - dir * pixel * .65, pointUp);
      vertex(center + dir * pixel * .65, pointUp);
      if (k)
        quad(ink, j - 2, j - 1, j + 1, j);
    }
  }

  // Thin the surveyed alignment at screen resolution. Always retain shared
  // page endpoints and use the same lateral axis at both copies of a seam.
  void road(const ContinentalNetwork &network, bool focused) {
    auto pages = network.query(origin, reach * radius + 12000.);
    for (auto key : pages) {
      const auto &page = network.pages[key];
      const auto &route = network.routes[page.route];
      bool trunk = route.edge.road == Road::Highway;
      if (!trunk && scale > 4.e6) continue;
      const double half = pixel * (trunk ? 1.12 : .58) * (focused ? 1.26 : 1.);
      const auto chart = network.stations(key);
      double last = chart.front().distance;
      for (const auto &s : chart) {
        const bool first = &s == &chart.front();
        if (!first && &s != &chart.back() && s.distance-last < pixel*.72)
          continue;
        last = s.distance;
        const auto side = glm::normalize(glm::cross(s.up,s.tangent)) * half;
        // A cartographic offset keeps the stroke above the orbital LOD.
        auto v = scale < 100000. ? s.position + s.up * (scale*.045)
                                 : s.up * (radius+10500.+std::min(pixel,1500.));
        unsigned j = vertex(v-side,s.up);
        vertex(v+side,s.up);
        if (!first)
          quad(trunk ? (route.reliefLink ? Gold : Amber) : Ivory, j-2,j,j+1,j-1);
      }
    }
  }

  // Subdivide the spherical budget polygons including skinny, nested belts.
  void zone(const Area &area, Ink ink) {
    auto &q = area.boundary;
    auto pieces = [&](unsigned a, unsigned b, unsigned c, unsigned d) {
      double width =
          std::max(glm::distance(q[a], q[b]), glm::distance(q[c], q[d]));
      return std::max(1u,
                      unsigned(std::ceil(width * std::sqrt(radius / 3600.))));
    };
    auto nx = pieces(0, 1, 2, 3), ny = pieces(0, 3, 1, 2);
    for (unsigned y = 0; y <= ny; ++y) {
      auto left = glm::mix(q[0], q[3], double(y) / ny);
      auto right = glm::mix(q[1], q[2], double(y) / ny);
      for (unsigned x = 0; x <= nx; ++x) {
        auto up = glm::normalize(glm::mix(left, right, double(x) / nx));
        auto j = vertex(lift(up, 0), up);
        if (x && y)
          quad(ink, j - nx - 2, j - nx - 1, j, j - 1);
      }
    }
  }

  Ink status(unsigned i) const {
    if (i < plan.progress.size()) {
      switch (plan.progress[i].state) {
      case Progress::Failed:
        return Rose;
      case Progress::Cancelled:
        return Violet;
      case Progress::Running:
        return Gold;
      case Progress::Waiting:
        return Slate;
      case Progress::Complete:
        break;
      }
    }
    auto &r = plan.regions[i];
    if (r.excluded == "ocean")
      return i < plan.survey.size() && plan.survey[i].dry ? Aqua : Blue;
    if (r.excluded == "ice" || r.excluded == "habitat")
      return Ivory;
    if (!r.excluded.empty())
      return Coral;
    if (i < plan.reason.size() && !plan.reason[i].empty())
      return Amber;
    return i < plan.survey.size() && plan.survey[i].recovered ? Sky : Mint;
  }

  // Anchor the crop symbol at the surveyed site. Its radius is derived
  // from the agricultural share, its hue from the highest suitability.
  Ink crop(unsigned i) const {
    auto &scores = plan.agriculture[i].scores;
    auto best = std::ranges::max_element(scores);
    switch (Crop(best - scores.begin())) {
    case Crop::Rice:
      return Mint;
    case Crop::Fruit:
    case Crop::Sugarcane:
      return Amber;
    case Crop::Timber:
    case Crop::Forage:
      return Grass;
    case Crop::Tea:
    case Crop::Vegetables:
      return Lime;
    default:
      return Wheat;
    }
  }

  bool zoning(unsigned mode) const {
    return mode == 2 && scale >= 100000. && scale <= 900000.;
  }

  void streamStatus(D up, const RegionProgress &task) {
    point(up, 7., task.state == Progress::Failed ? Rose : Gold, 8, 5);
    if (task.retries)
      point(up, 3., Ivory, 4, 6, false);
  }

  void land(unsigned mode, std::span<const RegionProgress> detail) {
    for (unsigned i = 0; i < plan.regions.size(); ++i) {
      const auto &r = plan.regions[i];
      if (mode == 6) {
        if (near(r.up)) {
          if (active(plan, i, detail))
            streamStatus(r.up, detail[i]);
          else
            point(r.up, 3.6, status(i), 4, 4);
        }
        continue;
      }
      if(mode==7) {
        const auto prior=r.features.macroSuitability;
        if(near(r.up)&&prior>=0.&&r.excluded.empty()&&plan.survey[i].usable) {
          const auto color=prior>.64?Mint:prior>.49?Aqua:prior>.34?Blue:Slate;
          point(r.up,1.2+3.3*prior,color,6,1.5,false);
        }
        continue;
      }
      const auto &l = plan.land[i];
      if (!zoning(mode) && near(r.up) && l.farmland > 0.) {
        double share = l.farmland / r.features.area;
        if (mode == 4) {
          point(r.up, 1.6 + 13. * std::sqrt(share), crop(i), 12, 2);
        } else if (mode == 2) {
          point(r.up, 2.5 + 12. * std::sqrt(share), Wheat, 12, 2);
        } else if (share > .05) {
          point(r.up, 3. + 6. * std::sqrt(share), Grass, 12, .5, false);
        }
      }
      // At regional zoom, use the actual buildable land allocation when
      // one display pixel is small enough to resolve individual belts.
      if (!zoning(mode) || !near(r.up, 3. / (1u << r.tile.level)))
        continue;
      for (auto &z : l.zones) {
        if (z.area < pixel * pixel * .3)
          continue;
        switch (z.use) {
        case Land::Industrial:
          zone(z, Violet);
          break;
        case Land::Green:
          zone(z, Lime);
          break;
        case Land::Commercial:
          zone(z, Amber);
          break;
        case Land::Civic:
          zone(z, Ivory);
          break;
        case Land::Suburban:
          zone(z, Gold);
          break;
        case Land::Urban:
          zone(z, Coral);
          break;
        case Land::Rural:
          zone(z, Sky);
          break;
        default:
          break;
        }
      }
    }
  }

  void settlement(const Place &p, unsigned mode) {
    if (!near(p.up))
      return;
    bool urban = p.type <= SettlementType::SmallCity;
    bool town = !urban && p.type <= SettlementType::SmallTown;
    bool farm = p.type == SettlementType::Farmstead;
    if (mode == 4 && !farm)
      return;
    if (mode == 5 && !(urban || town))
      return;
    if (mode == 2) {
      if (p.parent || zoning(mode))
        return;
      auto &l = plan.land[p.region];
      if (l.rural > 0.)
        point(p.up, 3.9, Sky, 8, 3, false);
      if (l.area(Land::Green) > 0.)
        point(p.up, 3.2, Lime, 8, 4, false);
      if (l.area(Land::Industrial) > 0.)
        point(p.up, 2.4, Violet, 4, 5, false);
      return;
    }
    auto ink = urban ? Coral : town ? Gold : farm ? Lime : Sky;
    if (mode == 1) {
      if (p.role == Function::Port)
        ink = Mint;
      if (p.role == Function::Industrial)
        ink = Violet;
    }
    if (mode == 0 || mode == 1 || mode == 3)
      boundary(p, ink);
    double size =
        std::clamp(.7 * std::log10(double(p.residents) + 2.), 1.3, 5.3);
    if (mode == 5)
      size = 1.9;
    else if (mode == 3)
      size *= 1.3;
    point(p.up, size, ink,
          urban  ? 12
          : town ? 8
                 : 4,
          urban  ? 6.
          : town ? 5.
                 : 4.,
          urban || town);
    if (urban && mode != 5)
      point(p.up, size * .36, Ivory, 8, 7, false);
  }

  std::shared_ptr<const Mesh> finish() {
    for (unsigned i = 0; i < Count; ++i) {
      auto &indices = groups[i];
      if (indices.empty())
        continue;
      mesh.subsets.push_back(
          {unsigned(mesh.indices.size()), unsigned(indices.size()), i});
      mesh.indices.insert(mesh.indices.end(), indices.begin(), indices.end());
    }
    if (mesh.indices.empty())
      return {};
    mesh.finalize();
    return std::make_shared<const Mesh>(std::move(mesh));
  }
};
} // namespace

CivilizationOverlay::CivilizationOverlay(const GlobalPlan &p,
                                         const ContinentalNetwork &n)
    : plan_(p), network_(n) {}

void CivilizationOverlay::draw(Frame &frame, D eye, double altitude,
                               unsigned mode,
                               std::span<const RegionProgress> detail) {
  const bool local = altitude < 5000.;
  D up = planet::unitDirection(eye);
  decltype(tasks_) tasks;
  if (mode == 6 && !detail.empty()) {
    auto cell = planet::locate(up, plan_.config.level);
    for (unsigned i = 0; i < std::min(detail.size(), plan_.regions.size()); ++i)
      if (active(plan_, i, detail) && (!local || plan_.regions[i].tile == cell))
        tasks.emplace_back(i, detail[i].state, detail[i].retries);
  }
  if (local && tasks.empty()) {
    mesh_.reset();
    scale_ = 0.;
    return;
  }
  double reach =
      local ? altitude / plan_.config.world.radius
            : std::sqrt(2. * altitude / (altitude + plan_.config.world.radius));
  if (layer_ != mode || tasks != tasks_ || (scale_ < 5000.) != local ||
      altitude > scale_ * 1.35 || altitude < scale_ * .74 ||
      glm::distance(focus_, up) > reach * .15) {
    Batch batch(plan_, up, altitude);
    // At landing distance the regional anchor may be far off screen. Show
    // only the transient request for the region under this camera.
    if (local)
      batch.streamStatus(up, detail[std::get<0>(tasks.front())]);
    else if (mode == 0 || mode == 2 || mode == 4 || mode == 6 || mode == 7)
      batch.land(mode, detail);
    if (!local && (mode == 0 || mode == 5 || mode == 7))
      batch.road(network_, mode == 5);
    if (mode != 6)
      for (auto &p : plan_.places)
        batch.settlement(p, mode);
    mesh_ = batch.finish();
    tasks_ = std::move(tasks);
    origin_ = batch.origin;
    focus_ = up;
    scale_ = altitude;
    layer_ = mode;
  }
  if (mesh_)
    submitInstance(
        frame, {mesh_, {}},
        glm::translate(glm::mat4(1), planet::relativeFloat(origin_, eye)),
        palette, false);
}
} // namespace omg::city
