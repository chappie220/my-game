#include "engine/settlement/home_state.hpp"
#include "engine/settlement/glazing.hpp"
#include "game/runtime/home_joinery.hpp"
#include "game/runtime/home_mesh.hpp"
#include "game/runtime/home_primitives.hpp"

namespace omg::city::home {
namespace {
using namespace joinery;
constexpr Paint pane{{.31, .54, .62}, Finish::Glass, .075f};
constexpr Paint stone{{.478, .448, .39}, Finish::Stone, .72f};

// Each entry light has its own aperture, including narrow sidelights
// and the two faces of a moving leaf. Maker panels otherwise use metres.
void entryPane(const Maker &m, Vec center, double width, double height) {
  const auto first = m.start();
  m.panel(center, X * width, Z * height, pane);
  for (auto i = first; i < m.start(); ++i)
    m.fit.mesh.vertices[i].uv /= glm::vec2(std::abs(width), height);
}

// The handle and keyway are subpixel across the road. Keep the real pivot,
// opening and kick rails, including the gap to the latch when the door moves.
void leaf(const Maker &m, const Joinery &j, const Building &b) {
  double w = j.width, h = j.height, t = j.half * 2.;
  auto key = b.designKey();
  if (j.d.hasViewer(b.use)) {
    auto design = key % 3;
    auto wood = design == 1 ? sixPanelFinish(key) : j.timber;
    m.box({0., 0., (h + .012) * .5}, {w, t, h - .012}, wood);
    auto inset = [&](double x, double z, double width, double height) {
      m.panel({x, -j.half - .003, z}, X * width, Z * height, tint(wood, .63f));
    };
    if (design == 2) {
      // Preserve the broad cuts rather than undersampling narrow grooves.
      double pitch = (h - .012) / plankCourses;
      for (unsigned i = 0; i < plankCourses; ++i) {
        auto stain = coursePaint(tint(wood, .82f), key, i);
        m.panel({boardStart * .5, -j.half - .003, .012 + pitch * (i + .5)},
                X * (w - boardStart), Z * pitch, stain);
      }
    } else {
      if (!design)
        inset(0., .562, w - .314, .69);
      for (double s : {-1., 1.}) {
        auto x = s * w * .2;
        if (design) {
          inset(x, .562, w * .29, .69);
          inset(x, h - .241, w * .29, .193);
        }
        double top = h - (design ? .465 : .143);
        inset(x, (1.14 + top) * .5, w * .29, top - 1.14);
      }
    }
  } else {
    auto [stock, stile, low, top] = glazedOpening(j, b.use, key);
    double span = w - stile * 2.;
    for (double s : {-1., 1.})
      m.box({s * (w - stile) * .5, 0., (h + .012) * .5}, {stile, t, h - .012},
            stock);
    auto rail = [&](double l, double r) {
      m.box({0., 0., (l + r) * .5}, {span, t, r - l}, stock);
    };
    rail(.012, low);
    rail(top, h);
    if (b.use == Use::Shop) {
      double split = top - span * .5 - .052;
      rail(split - .063, split);
    } else if (b.use == Use::Office)
      rail(.975, 1.074);
    for (double side : {-1., 1.})
      entryPane(m, {0., 0., (top + low) * .5}, span * side, top - low);
    m.panel({0., -j.half - .002, .098}, X * (span - .034), Z * .112, bronze);
  }
  m.panel({j.lock + .049 * j.hand, -j.half - .046, 1.025}, X * .128, Z * .035,
          bronze);
}

void entry(const Maker &base, const Plan &p, const Building &b,
           double progress) {
  auto &door = p.doors.front();
  Joinery j(door, b.designKey());
  auto cut = door.closed;
  auto passage = door.passage();
  auto m = base.at(j.base);
  double width = cut.size().x, height = cut.size().z;
  double side = (width - passage.size().x) * .5;
  auto trim = casingFinish(b);
  auto outside = -j.base.y;
  for (double s : {-1., 1.}) {
    m.box({s * (width + .141) * .5, outside - .024, height * .5},
          {.141, .048, height}, trim);
    entryPane(m, {s * (width - side) * .5, 0., height * .5}, side, height);
    m.box({s * (width - .055) * .5, 0., height * .5}, {.055, .09, height},
          trim);
    m.box({s * (passage.size().x + .041) * .5, 0., height * .5},
          {.041, .09, height}, trim);
  }
  m.box({0., outside - .024, height + .065}, {width + .282, .048, .13}, trim);
  m.box({0., outside - .42, height + .206}, {width + 1.38, .92, .122},
        graphite);
  double lintel = passage.size().z;
  entryPane(m, {0., 0., (height + lintel) * .5}, passage.size().x, height - lintel);
  m.box({0., 0., lintel + .024}, {width, .09, .048}, trim);
  // Leave the opening clear and bound the shaded hall behind the full swing.
  double back = j.width + .36;
  m.box({0., back, height * .5}, {width, .025, height}, recess);
  m.box({0., back * .5, -.04}, {width, back, .08}, darkOak);
  for (double s : {-1., 1.})
    m.box({s * (width + .025) * .5, back * .5, height * .5},
          {.025, back, height}, darkOak);
  for (auto &step : p.surfaces)
    if (step.hi.y <= 0.)
      base.box(step.center(), step.size(), stone);
  auto angle = door.angle(progress);
  auto center = door.rotate(Point(j.base), progress);
  leaf(base.at(Vec(center, j.base.z), {std::cos(angle), std::sin(angle), 0.}),
       j, b);
}

// The two fixed porch lights subtend only a few pixels from the street.
// Project their radiant centre into each triangle's basis. Unlike vertex
// colours, these linear offsets reconstruct a smooth falloff on large piers.
void projectLight(Vertex &v, Vec source, double intensity, double reveal) {
  auto delta = source - Vec(v.position);
  auto n = Vec(v.normal);
  // All reduced surfaces are vertical or horizontal. Use the same basis
  // across a whole face, even for vertices above the canopy or in the hall.
  if (std::abs(n.z) < .5)
    v.uv = {-n.y * delta.x + n.x * delta.y, delta.z};
  else
    v.uv = Point(delta);
  double depth = std::max(0., glm::dot(n, delta));
  double outside =
      1. - glm::smoothstep(reveal + .02, reveal + .4, double(v.position.y));
  v.metalRough = {-1. - depth, .1 * intensity * outside};
}
} // namespace

bool StreetState::matches(const State *current) const {
  if (!current)
    return progress == 0. && lights.empty() && windows.empty();
  return progress == current->doors.at(0) && lights == current->lights &&
         windows == current->windows;
}

bool StreetState::lit(const Plan &p, Id room) const {
  if (!p.powered)
    return false;
  if (lights.empty())
    return true;
  auto it = std::ranges::find(p.rooms, room, &Room::id);
  return lights.at(it - p.rooms.begin());
}

void detail::streetWindow(Mesh &mesh, const Plan &p, Use use, size_t index,
                          const StreetState &state) {
  auto &w = p.windows.at(index);
  unsigned u = w.wall % 2, v = 1 - u;
  bool high = w.wall == 1 || w.wall == 2;
  auto box = w.opening;
  double depth = box.center()[v];
  box.lo[v] = box.hi[v] = depth;
  double middle = box.center()[u];
  bool open = !state.windows.empty() && state.windows.at(index);
  auto room = std::ranges::find(p.rooms, w.room, &Room::id);
  if (room == p.rooms.end() || w.wall >= 4)
    throw std::invalid_argument("invalid street window");
  const bool patio = box.lo.z < room->clear.lo.z + .001;
  const auto features = modeledFrame | (patio ? patioGlass : 0);
  const auto coating = p.planetary
      ? surveyedGlass(use, box.lo.z - room->clear.lo.z, 2, features)
      : glassTag(use, 2, features);
  double reach = std::abs(room->clear.center()[v] - depth);
  double light = state.lit(p, w.room) ? .14 / (3. + reach * reach) : 0.;
  Builder m{mesh};
  auto glass = [&](Box area, bool reflective) {
    auto start = mesh.vertices.size();
    m.face(area, v, high, {{.141, .153, .16}});
    for (auto i = start; i < mesh.vertices.size(); ++i) {
      auto &vertex = mesh.vertices[i];
      auto z = (vertex.position.z - box.lo.z) / box.size().z;
      // Integrate the unresolved room into the pane, with more return
      // near the ceiling. Preserve a dark recess behind an open sash.
      float glow = float(light * (.18 + .82 * z * z));
      if (reflective) {
        const double along = (vertex.position[u]-area.lo[u])/area.size()[u];
        vertex.uv = {w.wall < 2 ? along : 1.-along, z};
        vertex.metalRough = {-1.f - glow, coating};
      } else
        vertex.metalRough = {-1.f - glow * 6.f, 1.4f};
    }
  };
  if (open) {
    auto gap = box;
    gap.hi[u] = middle;
    glass(gap, false);
    box.lo[u] = middle;
  }
  glass(box, true);
  auto bar = box;
  bar.lo[u] = middle - .034;
  bar.hi[u] = middle + .034;
  bar.hi[v] = bar.lo[v] = depth + (high ? .03 : -.03);
  m.face(bar, v, high, {iron, Finish::Steel, .43f});
  if (patio) {
    const double pull = open ? box.hi[u] - .06 : middle - .06;
    bar.lo[u] = pull - .02;
    bar.hi[u] = pull + .02;
    bar.lo.z = box.lo.z + .84;
    bar.hi.z = box.lo.z + 1.46;
    m.face(bar, v, high, {copper, Finish::Brass, .36f});
  }
}

Mesh streetShell(const Plan &p, const Building &b, const StreetState &state, std::optional<Id> place) {
  double progress = state.progress;
  if (p.levels.empty() || p.levels.size() != b.floors || p.doors.empty() ||
      p.building != b.id || p.doors.front().from ||
      (!state.lights.empty() && state.lights.size() != p.rooms.size()) ||
      (!state.windows.empty() && state.windows.size() != p.windows.size()) ||
      !(progress >= 0. && progress <= 1.))
    throw std::invalid_argument("invalid street shell");

  Shell shell;
  auto &mesh = shell.structure;
  mesh = buildingCover(b,place);
  // The cover is already in survey space. Combine the reduced local wall
  // and entrance sections into the same draw before publishing its bounds.
  auto first = mesh.vertices.size();
  mesh.subsets.clear();
  for (unsigned k = 0; k < p.levels.size(); ++k)
    detail::exteriorWalls(shell, p, b, k, &state);
  auto sconce = detail::appendEntrance(mesh, p, b, true);
  auto lens = porchBulb(p);
  auto source = sconce ? glm::mix(lens, *sconce, .4) : lens;
  double intensity = sconce ? 11.5 : 6.9;
  bool hall = state.lit(p, p.doors.front().to);
  Fitout fit;
  fit.mesh = std::move(mesh);
  entry(craft::Maker{fit}, p, b, progress);
  mesh = std::move(fit.mesh);
  glm::mat3 axes(glm::vec3(p.x, 0.), glm::vec3(p.y, 0.), glm::vec3(0., 0., 1.));
  for (auto it = mesh.vertices.begin() + first; it != mesh.vertices.end();
       ++it) {
    auto &v = *it;
    // Glazing and luminous surfaces carry a constant radiance term.
    // Lit opaque surfaces use projected distance in the standard pass.
    if (v.metalRough.y >= 0. && v.metalRough.x <= -2.f) {
      if (v.metalRough.x == finish(Finish::Glass, 1.f).x)
        v.metalRough = {hall ? -1.039f : -1.f, glassTag(b.use,2,modeledFrame)};
      else if (!p.powered)
        v.metalRough = {-1.f, .72f};
      else if (v.metalRough.x == finish(Finish::Luminous, 1.f).x)
        v.metalRough = {-2.85f, 1.4f};
      else
        projectLight(v, source, intensity, p.thickness);
    }
    v.position = p.world(Vec(v.position));
    v.normal = axes * v.normal;
    v.tangent = {axes * glm::vec3(v.tangent), v.tangent.w};
  }
  mesh.finalize();
  return std::move(mesh);
}
} // namespace omg::city::home
