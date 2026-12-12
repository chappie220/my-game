#include "game/runtime/settlement_view.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/global.hpp"
#include "engine/settlement/replay.hpp"
#include "engine/settlement/scenarios.hpp"
#include "engine/settlement/traversal.hpp"
#include "game/runtime/crossing.hpp"
#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <iostream>
#include <numeric>
namespace omg::city {
namespace {
using V = glm::vec3;
using D = glm::dvec3;
constexpr V up{0, 0, 1};
enum Debug : unsigned {
  Boundary = 1,
  Suitability = 2,
  Centerlines = 4,
  Hierarchy = 8,
  Junctions = 16,
  BlocksView = 32,
  Parcels = 64,
  Footprints = 128,
  Slope = 256,
  Flood = 512,
  UtilitiesView = 1024,
  Capacity = 2048
};
V ramp(double value) {
  return glm::mix(V{.025, .55, .38}, V{1, .055, .015},
                  float(std::clamp(value, 0., 1.)));
}
V surveyNormal(const Grid &g, unsigned i) {
  unsigned n = g.side();
  auto diff = [&](unsigned j) {
    return float((g.at(j).height - g.at(i).height) / g.pitch);
  };
  float dx = i % n + 1 < n ? diff(i + 1) : -diff(i - 1);
  float dy = i + n < n * n ? diff(i + n) : -diff(i - n);
  return glm::normalize(V{-dx, -dy, 1});
}
std::shared_ptr<Mesh> terrain(const Grid &g, unsigned layers) {
  auto m = std::make_shared<Mesh>();
  unsigned n = g.side();
  m->vertices.reserve(n * n);
  for (unsigned i = 0; i < n * n; ++i) {
    auto &c = g.at(i);
    auto p = g.point(i);
    auto color = landColor(c);
    bool map = layers & (Hierarchy | Parcels | Footprints);
    if (map)
      color = c.height <= 0 ? V{.015, .11, .18} : V{.055, .078, .102};
    float variation = float(.12 * std::sin(.08 * p.x + .11 * p.y) +
                            .065 * std::sin(.27 * p.y - .04 * p.x));
    double border = std::max(std::abs(p.x), std::abs(p.y)) / g.extent();
    if (!map)
      color *= 1.f + variation *
                         float(c.vegetation * std::min(1., (1. - border) * 6));
    if (layers & Slope)
      color = ramp(c.slope * 10);
    if (layers & Flood)
      color = glm::mix(color, V{.02, .23, 1}, float(c.flood));
    m->vertices.push_back({V(p, c.height), surveyNormal(g, i), color});
    if (i % n + 1 < n && i + n < n * n)
      m->indices.insert(m->indices.end(),
                        {i, i + 1, i + n + 1, i, i + n + 1, i + n});
  }
  m->finalize();
  return m;
}
// Extend the four exact survey edges with progressively coarser rings.
// These samples are for distant visual context only, never for construction.
std::shared_ptr<Mesh> surroundings(const Grid &g, const Config &config,
                                   D direction) {
  auto mesh = std::make_shared<Mesh>();
  auto &m = *mesh;
  auto basis = planet::Tangent::at(direction * config.world.radius);
  for (unsigned edge = 0; edge < 4; ++edge) {
    auto pos = [&](double r, double t) {
      Point p{r * (2 * t - 1), -r};
      for (unsigned i = 0; i < edge; ++i)
        p = Point(-p.y, p.x);
      return p;
    };
    double r = g.extent();
    unsigned prev = m.vertices.size(), n = g.side() - 1;
    for (unsigned i = 0; i <= n; ++i) {
      auto p = glm::round(pos(r, double(i) / n));
      auto at = (p + r) / g.pitch;
      unsigned index = unsigned(at.y) * g.side() + unsigned(at.x);
      auto &c = g.at(index);
      m.vertices.push_back(
          {V(p, c.height), surveyNormal(g, index), landColor(c)});
    }
    for (double step = 6; r < 3200; step = std::min(144., step * 1.52)) {
      r += step;
      unsigned next = m.vertices.size(), count = std::max(36u, n / 2);
      for (unsigned i = 0; i <= count; ++i) {
        Point p = pos(r, double(i) / count);
        auto u = glm::normalize(basis.planet(D(p, 0)));
        auto c = planet::sample(config.world, u);
        auto normal = V(glm::transpose(basis.axes) * c.normal);
        double gap = r - g.extent();
        if (gap < 70.) {
          auto q = glm::round((p * (g.extent() / r) + g.extent()) / g.pitch);
          unsigned index = unsigned(q.y) * g.side() + unsigned(q.x);
          normal =
              glm::normalize(glm::mix(surveyNormal(g, index), normal,
                                      float(glm::smoothstep(0., 70., gap))));
        }
        m.vertices.push_back(
            {V(p, c.height), normal,
             c.height <= 0 ? landColor(Ground{.height = 0, .water = c.water})
                           : c.color});
      }
      for (unsigned i = 0, j = 0; i < n || j < count;) {
        if (i == n || (j < count && (j + 1) * n <= (i + 1) * count)) {
          m.indices.insert(m.indices.end(), {prev + i, next + j, next + j + 1});
          ++j;
        } else {
          m.indices.insert(m.indices.end(), {prev + i, next + j, prev + i + 1});
          ++i;
        }
      }
      n = count;
      prev = next;
    }
  }
  m.finalize();
  return mesh;
}
bool clear(const Snapshot &s, Point p) {
  for (auto &j : s.graph.intersections)
    if (glm::distance(p, s.graph.nodes[j.node].p) < j.radius + 2.)
      return false;
  for (auto &e : s.graph.edges)
    for (size_t i = 1; i < e.line.size(); ++i) {
      auto a = e.line[i - 1], d = e.line[i] - a;
      if (glm::distance(p,
                        a + d * std::clamp(glm::dot(p - a, d) / glm::dot(d, d),
                                           0., 1.)) < e.width * .5 + 2.5)
        return false;
    }
  for (auto &b : s.buildings) {
    Point lo = b.footprint.front(), hi = lo;
    for (auto q : b.footprint) {
      lo = glm::min(lo, q);
      hi = glm::max(hi, q);
    }
    if (glm::distance(p, glm::clamp(p, lo, hi)) < 3.)
      return false;
  }
  return true;
}
} // namespace
std::shared_ptr<Mesh> surveySurface(const Snapshot &s) {
  auto mesh = terrain(*s.grid, 0);
  surfaceLots(*mesh, s, false, false);
  // The planet and survey sample at different pitches. Blend the edge back
  // under the planet surface while keeping the 2 m colour layer visible.
  for (auto &v : mesh->vertices) {
    auto d = std::max(std::abs(v.position.x), std::abs(v.position.y));
    v.position.z +=
        float(.065 - .32 * glm::smoothstep(s.grid->extent() - 10.,
                                           s.grid->extent(), double(d)));
  }
  mesh->finalize();
  return mesh;
}
SettlementView::SettlementView(const RuntimeConfig &c, ResourceManager &catalog,
                               Scene &scene)
    : launch_(c), stream_(catalog), pages_(catalog),
      camera_(scene.createCamera({1, -1, 1}, {})), layers_(c.layers),
      view_(c.cityView) {
  if (c.settlement.starts_with("metro-")) {
    metro_.emplace(c, catalog, camera_);
    return;
  }
  Request r{};
  unsigned region{};
  if (c.settlement.starts_with("study-")) {
    auto &s = study(std::string_view(c.settlement).substr(6));
    auto plan = planSettlements(s.config());
    r.config = localStudy(s, plan);
    std::cout << "study=" << s.key << " plan=" << plan.id
              << " region=" << s.region << " profile=" << name(s.identity)
              << "\n";
    region = s.region;
    regional_.emplace(catalog,
                      std::make_shared<const GlobalPlan>(std::move(plan)));
  } else if (c.settlement == "global" || c.settlement == "metro") {
    GlobalConfig spec;
    spec.world.seed = c.seed;
    spec.level = c.regionLevel.value_or(spec.level);
    spec.population = c.population.value_or(spec.population);
    auto plan = c.cityPlan.empty() ? planSettlements(spec) : replay(c.cityPlan);
    if (plan.centers.empty())
      throw std::runtime_error(
          "no global settlement fits the population and terrain");
    auto primary = std::ranges::max_element(plan.places, {}, [](auto &place) {
      return std::pair{!place.parent,place.residents};
    });
    Id id = c.center.value_or(c.settlement == "metro" ? primary->id : plan.centers.front().id);
    r.config = plan.local(id);
    std::cout << "Global plan=" << plan.id << " regions=" << plan.regions.size()
              << " centers=" << plan.centers.size()
              << " corridors=" << plan.transport.corridors.size()
              << " center=" << id << '\n';
    auto place=std::ranges::find(plan.places, id, &Place::id);
    if(c.settlement=="metro" || (view_!="walk" && !c.layers && c.cityChanges.empty() &&
         !place->parent && place->type<=SettlementType::SmallCity)){
      metro_.emplace(c,catalog,camera_,std::make_shared<const GlobalPlan>(std::move(plan)),id);
      return;
    }
    region = place->region;
    regional_.emplace(catalog,
                      std::make_shared<const GlobalPlan>(std::move(plan)));
  } else {
    r.config = scenario(c.settlement);
    r.config.world.seed = c.seed;
    r.config.rings = c.rings;
    if (r.config.rings > 1)
      r.config.kind = c.rings == 2 ? Kind::Town : Kind::Urban;
  }
  if (!c.cityChanges.empty())
    r.edits = readChanges(c.cityChanges, r.config.key());
  r.deferPavement = r.config.rings > 1 && view_ != "walk";
  key_ = r.key();
  config_ = r.config;
  if (regional_)
    regional_->request(region, 0., std::move(r));
  else
    stream_.request(std::move(r));
  auto &camera = *scene.entities().get<Camera>(camera_);
  camera.farPlane = 5000;
  camera.nearPlane = .6;
  if (view_ == "street")
    camera.nearPlane = .16;
  if (c.orthographic) {
    camera.mode = Projection::Orthographic;
    pitch_ = 1.569;
  }
  if (c.moveCamera) {
    distance_ = 32;
    pitch_ = .35;
  }
}
void SettlementView::prepare() {
  auto &s = *data_;
  auto &g = *s.grid;
  auto &l = s.site.layout;
  if (!distance_)
    distance_ = (l.rings + .48) * l.spacing * 2.85;
  else if (!s.buildings.empty()) {
    auto &b = s.buildings.front();
    center_ = b.entrance;
    yaw_ = b.orientation;
  }
  if (view_ == "junction") {
    auto hub =
        std::ranges::min_element(s.graph.intersections, {}, [&](auto &j) {
          return glm::length(s.graph.nodes.at(j.node).p) +
                 (j.kind == Junction::Cross ? 0. : 2000.);
        });
    if (hub != s.graph.intersections.end())
      center_ = s.graph.nodes[hub->node].p;
    distance_ = 76;
    pitch_ = 1.12;
  } else if (view_ == "street") {
    // Stand on the sidewalk of a populated arterial, facing its next hub.
    double bestScore = -1.;
    for (auto &edge : s.graph.edges) {
      if (edge.road == Road::Highway)
        continue;
      for (size_t k = 1; k < edge.line.size(); k++) {
        auto a = edge.line[k - 1], b = edge.line[k];
        if (glm::length(b) > glm::length(a))
          std::swap(a, b);
        auto d = glm::normalize(b - a);
        double score =
            glm::distance(a, b) + (edge.road == Road::Arterial ? 110. : 0.);
        for (auto &building : s.buildings)
          if (glm::distance(building.entrance, (a + b) * .5) < 45.)
            score += 11.;
        if (score <= bestScore)
          continue;
        bestScore = score;
        center_ =
            glm::mix(a, b, .39) + Point(d.y, -d.x) * (edge.width * .5 - .78);
        yaw_ = std::atan2(-d.x, d.y) + .16;
      }
    }
    pitch_ = -.12;
    distance_ = 24;
  } else if (view_ == "skyline") {
    distance_ = l.spacing * l.rings * 1.61;
    pitch_ = .41;
    yaw_ = .68;
  }
  planting_ = plantStreets(s);
  farms_ = farmMesh(s);
  auto &best = s.site.candidates[*s.site.chosen];
  if (config_.region && config_.region->alignment) {
    auto &p = *config_.region->alignment;
    auto d = glm::normalize(
        Point(p.nodes.back().position - p.nodes.front().position));
    yaw_ = std::atan2(-d.x, d.y) + .48;
    distance_ = 475;
    pitch_ = .49;
    if (p.structures.front().kind == Crossing::Tunnel) {
      center_ = Point(p.nodes[p.structures.front().first].position) + d * 7.;
      yaw_ = std::atan2(-d.x, d.y) + .095;
      pitch_ = .18;
      distance_ = 35.;
    } else {
      yaw_ += .71;
      distance_ = 338.;
      pitch_ = .29;
    }
    std::cout << "route=" << p.id << " meters=" << p.meters
              << " structures=" << p.structures.size() << " grade=" << p.grade
              << "\n";
  }
  if (config_.rings > 1 && view_ != "walk")
    pages_.init(s, key_);
  horizon_ = surroundings(g, config_, best.up);
  auto strips = std::ranges::count(s.blocks.blocks, true, &Block::openFrontage);
  std::cout << "Settlement " << l.id << " center=" << best.up.x << ","
            << best.up.y << "," << best.up.z << " score=" << best.score
            << " capacity=" << l.population << " roads=" << s.graph.edges.size()
            << " blocks=" << s.blocks.blocks.size() - strips
            << " outer_strips=" << strips << " parcels=" << s.parcels.size()
            << " fields=" << s.fields.size()
            << " buildings=" << s.buildings.size() << '\n';
  std::cout << "irrigation_L_day=" << s.irrigation.delivered
            << " supply_L_day=" << s.irrigation.capacity << "\n";
  for (auto &n : s.utilities.networks)
    std::cout << "network=" << int(n.kind) << " served=" << n.served
              << " demand=" << n.demand << " capacity=" << n.capacity << '\n';
  for (unsigned i = 0; i < g.side() * g.side(); ++i) {
    auto &c = g.at(i);
    auto key = derive(l.id, 401, i);
    if ((key % 100000) >=
            c.vegetation *
                std::min(3800., 130000000. / (g.side() * g.side())) ||
        c.water > .1 || c.flood > .6)
      continue;
    auto p = g.point(i);
    double fringe = std::max(std::abs(p.x), std::abs(p.y)) / g.extent();
    if (fringe > .78 && (key >> 32) % 1000 < 1000. * (fringe - .78) / .22)
      continue;
    if (l.rings > 1 && std::abs(p.x) < l.rings * l.spacing &&
        std::abs(p.y) < l.rings * l.spacing)
      continue;
    if (!clear(s, p) || onField(s, p))
      continue;
    float scale = .62f + float((key >> 20) % 100) * .008f;
    auto m = glm::translate(glm::mat4(1), V(p, c.height));
    m = glm::rotate(m, float(key % 628) * .01f, up);
    trees_.push_back(
        glm::scale(glm::rotate(m, 1.5707963f, V{1, 0, 0}), V(scale)));
  }
  debug();
  if (view_ == "walk")
    walk_.emplace(launch_,s,config_,*overlay_,key_);
}
void SettlementView::debug() {
  auto &s = *data_;
  auto &grid = *s.grid;
  terrain_ = terrain(grid, layers_);
  if (config_.region && config_.region->alignment)
    crossing_ = std::make_shared<Mesh>(
        buildCrossing(*config_.region->alignment, grid, *terrain_));
  if (!(layers_ & (Slope | Flood | Hierarchy)) ||
      (layers_ & (Parcels | Footprints)))
    surfaceLots(*terrain_, s, layers_ & Parcels, layers_ & Footprints);
  if (view_ == "walk") {
    // Keep the survey's soil, water and plant distribution, including
    // subtle changes across a parcel or a climate transition.
    for (unsigned i = 0; i < terrain_->vertices.size(); ++i) {
      auto &v = terrain_->vertices[i];
      auto &g = grid.at(i);
      v.metalRough = home::finish(home::Finish::GroundCover, .9f);
      v.uv = {g.vegetation, std::max(g.water, g.river)};
    }
  }
  overlay_ = std::make_shared<Mesh>();
  auto &m = *overlay_;
  auto stroke = [&](Point a, Point b, double width, V tint, double lift = .42) {
    double len = glm::distance(a, b);
    if (len < 1e-6)
      return;
    Point v = (b - a) / len;
    Point n = Point(-v.y, v.x) * (.5 * width);
    unsigned segments = unsigned(std::ceil(len / 2.));
    for (unsigned k = 0; k <= segments; ++k) {
      auto p = glm::mix(a, b, double(k) / segments);
      unsigned i = m.vertices.size();
      for (auto q : {p - n, p + n}) {
        auto clamped =
            glm::clamp(q, Point(-grid.extent()), Point(grid.extent()));
        m.vertices.push_back({V(q, grid(clamped).height + lift), up, tint});
      }
      if (k)
        m.indices.insert(m.indices.end(),
                         {i - 2, i, i + 1, i - 2, i + 1, i - 1});
    }
  };
  auto outline = [&](const Polygon &p, double width, V tint,
                     double lift = .45) {
    for (size_t i = 0; i < p.size(); ++i)
      stroke(p[i], p[(i + 1) % p.size()], width, tint, lift);
  };
  auto &site = s.site;
  for (auto &e : s.irrigation.links) {
    auto a = s.irrigation.nodes[e.from].p, b = s.irrigation.nodes[e.to].p;
    if (e.kind == WaterLink::Canal || e.kind == WaterLink::Drainage ||
        (layers_ & UtilitiesView))
      stroke(a, b, (layers_ & UtilitiesView) ? 1.6 : .58,
             e.kind == WaterLink::Drainage ? V{.12, .32, .34}
                                           : V{.04, .42, .65},
             .12);
  }
  if (!(layers_ & (Hierarchy | Footprints | Parcels)))
    for (const auto &lot : s.parcels)
      if (lot.form == Form::Park) {
        auto core =
            std::accumulate(lot.boundary.begin(), lot.boundary.end(), Point{}) /
            double(lot.boundary.size());
        auto front = glm::normalize(lot.boundary[1] - lot.boundary[0]);
        auto entry = lot.access + Point(front.y, -front.x) * .76;
        bool passable = true;
        auto count = unsigned(std::ceil(glm::length(core - entry)));
        for (unsigned k = 0; k <= count; ++k) {
          auto sample =
              grid(glm::mix(entry, core, double(k) / std::max(1u, count)));
          if (sample.water >= .35 || sample.river >= .5 || sample.slope > .15 ||
              sample.flood >= .8) {
            passable = false;
            break;
          }
        }
        if (passable)
          stroke(entry, core, 2.2, {.64, .54, .39}, .065);
      }
  if (!(layers_ & (Hierarchy | Parcels)) || (layers_ & Footprints))
    for (auto &b : s.buildings) {
      auto parcel = std::ranges::find(s.parcels, b.parcel, &Parcel::id);
      if (parcel == s.parcels.end())
        continue;
      if (!b.serviceBay.empty() && !layers_) {
        auto &pad = b.serviceBay;
        auto a = (pad[0] + pad[3]) * .5, c = (pad[1] + pad[2]) * .5;
        stroke(a, c, glm::length(pad[3] - pad[0]), {.18, .18, .17}, .08);
        outline(pad, .13, {.88, .83, .63}, .10);
      }
      auto u = glm::normalize(parcel->boundary[1] - parcel->boundary[0]);
      auto apron = parcel->access + .8 * Point(u.y, -u.x);
      stroke(apron, b.entrance, layers_ & Footprints ? 1.55 : 1.91,
             layers_ & Footprints ? V{1, .94, .72} : V{.53, .46, .34},
             layers_ & Footprints ? .68 : home::approachLift);
    }
  if (layers_ & Boundary)
    outline(site.layout.boundary, 1.7, {1, .85, .05});
  if (layers_ & Suitability) {
    for (auto &a : site.candidates) {
      auto p = a.offset - site.candidates[*site.chosen].offset;
      V color = a.rejected.empty() ? ramp(1. - a.score / 6.) : V{1, 0, 0};
      auto edge = glm::clamp(p, Point(-grid.extent()), Point(grid.extent()));
      if (&a == &site.candidates[*site.chosen])
        color = {1, .88, .02};
      stroke(p - Point(6, 0), p + Point(6, 0), 12, color,
             3. + a.ground.height - grid(edge).height);
    }
  }
  constexpr V hierarchy[] = {{1, .04, .01}, {1, .37, .02},   {1, .84, .04},
                             {.21, .56, 1}, {.62, .15, .95}, {.13, 1, .52}};
  if (layers_ & (Centerlines | Hierarchy))
    for (auto &e : s.graph.edges)
      for (size_t k = 1; k < e.line.size(); ++k)
        stroke(e.line[k - 1], e.line[k],
               layers_ & Hierarchy ? e.width * .75 : .68,
               layers_ & Hierarchy ? hierarchy[int(e.road)] : V{.1, 1, .9});
  if (layers_ & Junctions)
    for (auto &j : s.graph.intersections) {
      outline(j.boundary, .5, {1, .85, .72}, .52);
      outline(j.exclusion, .86, {1, .048, .19}, .55);
    }
  if (layers_ & BlocksView)
    for (auto &b : s.blocks.blocks)
      outline(b.boundary, 1.1,
              b.openFrontage ? V{.04, .92, .81} : V{1, .4, .01}, .65);
  if (layers_ & Parcels)
    for (auto &p : s.parcels)
      outline(p.boundary, 1.05, {.025, .043, .056});
  if (layers_ & Footprints)
    for (auto &b : s.buildings)
      outline(b.footprint, .99, {.92, .98, 1}, .54);
  if (layers_ & (UtilitiesView | Capacity))
    for (auto &n : s.utilities.networks) {
      unsigned k = unsigned(n.kind);
      for (auto &e : n.links) {
        auto a = n.nodes[e.from].p, b = n.nodes[e.to].p;
        double load = e.capacity > 0 ? e.flow / e.capacity : 1.;
        V tint = layers_ & Capacity ? ramp(load) : hierarchy[2 + k];
        auto delta = Point(double(k) - 1.5) * (1.05);
        stroke(a + delta, b + delta, .77, tint, .68 + .08 * k);
      }
    }
  if (!m.indices.empty())
    m.finalize();
  std::cout << "Settlement layers=" << layers_ << "\n";
}
void SettlementView::update(Frame &frame, Scene &scene, const Window &window,
                            const FrameTiming &timing, float aspect, unsigned index) {
  if(metro_){
    ready_=metro_->update(frame,scene,window,timing,aspect,index);
    return;
  }
  if (!data_) {
    if (!(regional_ ? regional_->poll() : stream_.poll()))
      return;
    data_ = regional_ ? regional_->active().local : stream_.active();
    if (!data_ || !data_->grid || !data_->site.chosen)
      throw std::runtime_error("no surveyed site at the selected settlement");
    prepare();
  }
  auto &s = *data_;
  D eye;
  if (walk_) {
    frame.draws.clear();
    frame.visible = frame.culled = 0;
    walk_->camera(frame,scene,camera_,window,timing,aspect,index);
    eye = frame.eyeWorld;
    ready_ = true;
    if (walk_->cutaway()) {
      walk_->draw(frame);
      return;
    }
  } else {
    auto &g = *s.grid;
    auto input = window.controls();
    auto &keys = window.input();
    auto mask = layers_;
    for (unsigned i = 0; i < 12; ++i)
      if (keys.button(Key(i < 10 ? 30 + i : 45 + i - 10)).pressed)
        layers_ ^= 1u << i;
    if (keys.button(Key::tab).pressed)
      layers_ = layers_ ? 0 : Boundary | Hierarchy | Junctions | Parcels;
    if (mask != layers_)
      debug();
    distance_ =
        std::clamp(distance_ * std::exp(-.13 * keys.mouseWheel().y), 14., 3200.);
    yaw_ += input.drag * .005;
    pitch_ = std::clamp(pitch_ + timing.variableDelta *
                                     (int(keys.button(Key::up).down) -
                                      int(keys.button(Key::down).down)),
                        view_ == "street" ? -1.4 : .15, 1.569);
    Point right{std::cos(yaw_), std::sin(yaw_)}, forward{-right.y, right.x};
    center_ += timing.variableDelta * distance_ * .42 *
               (double(input.sideways) * right + double(input.forward) * forward);
    center_ = glm::clamp(center_, Point(-g.extent()), Point(g.extent()));
    D target{center_, g(center_).height + 2.};
    eye = target + distance_ * D(-forward * std::cos(pitch_), std::sin(pitch_));
    if (view_ == "street") {
      eye = D(center_, g(center_).height + 1.85);
      target = eye + distance_ * D(forward * std::cos(pitch_), -std::sin(pitch_));
    }
    auto &pose = scene.transform(camera_);
    pose.position = eye;
    pose.rotation = glm::quatLookAtRH(V(glm::normalize(target - eye)), up);
    auto &camera = *scene.entities().get<Camera>(camera_);
    camera.orthographicHeight = float(distance_);
    frame.orthographic = camera.mode == Projection::Orthographic;
    frame.viewProjection = scene.cameraViewProjection(camera_, aspect);
    frame.eyeWorld = V(eye);
    frame.draws.clear();
    frame.visible = frame.culled = 0;
    frame.clear = {.36, .59, .82};
    auto light = glm::normalize(V{-.52, -.77, .81});
    float radius = std::min(float(distance_ * .8), float(g.extent() * 1.5));
    auto shadow = glm::orthoRH_ZO(-radius, radius, -radius, radius, 1.f,
                                  5 * radius + 120.f);
    shadow[1][1] *= -1;
    frame.light = {light,
                   shadow * glm::lookAtRH(V(target) + light * (2 * radius + 60),
                                          V(target), up)};
    frame.light.intensity = 4.6f;
  }
  std::array<Material, 8> materials{};
  auto draw = [&](const Mesh &mesh, bool casts = true) {
    if (!mesh.indices.empty())
      submitInstance(frame,
                     Geometry{std::shared_ptr<const Mesh>(data_, &mesh), {}},
                     glm::mat4(1), materials, casts);
  };
  if (layers_ & (Hierarchy | Parcels | Footprints)) {
    if (!backdrop_) {
      backdrop_ = std::make_shared<Mesh>(*horizon_);
      for (auto &v : backdrop_->vertices)
        v.albedo = v.position.z <= 0 ? V{.015, .11, .18} : V{.055, .078, .102};
    }
    submitInstance(frame, Geometry{backdrop_, {}}, glm::mat4(1), materials,
                   false);
  } else
    submitInstance(frame, Geometry{horizon_, {}}, glm::mat4(1), materials,
                   false);
  if (walk_)
    for (auto &material : materials)
      material.model = Material::Model::Interior;
  submitInstance(frame, Geometry{terrain_, {}}, glm::mat4(1), materials, false);
  if (crossing_)
    submitInstance(frame, Geometry{crossing_, {}}, glm::mat4(1), materials);
  draw(s.pavement.streets, false);
  draw(s.pavement.sidewalks);
  draw(s.pavement.junctions, false);
  if (!overlay_->indices.empty())
    submitInstance(frame, Geometry{overlay_, {}}, glm::mat4(1), materials,
                   false);
  if (walk_)
    for (auto &material : materials)
      material.model = Material::Model::Standard;
  bool buildings = !(
      layers_ & (Hierarchy | Parcels | Footprints | UtilitiesView | Capacity));
  ready_ = walk_ || config_.rings == 1 || pages_.draw(frame, data_, buildings);
  if (!walk_ && buildings && config_.rings == 1) {
    for (auto &b : s.buildings) {
      auto d = glm::distance(eye, D(b.entrance, b.base));
      if (d > std::max(460., distance_ * 1.6)) {
        homes_.erase(b.id);
        continue;
      }
      auto &entry = homes_[b.id];
      auto &mesh = d < 340 ? entry.mesh : entry.distant;
      if (!mesh)
        mesh = std::make_shared<Mesh>(buildingMesh(b, d < 340));
      submitInstance(frame, Geometry{mesh, {}}, glm::mat4(1), materials);
    }
  }
  if (!layers_) {
    if (farms_)
      submitInstance(frame, Geometry{farms_, {}}, glm::mat4(1), materials);
    for (auto &tree : planting_.trees)
      submitInstance(frame, tree.palm ? planting_.palm : planting_.crown,
                     tree.transform, materials);
    for (auto &m : trees_)
      submitInstance(frame, plants_.tree(), m, materials);
  }
  if (walk_) walk_->draw(frame);
}
} // namespace omg::city
