#include "game/runtime/home_scene.hpp"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace omg::city::home {
namespace {
using V = glm::vec3;
using M = glm::mat4;
using Model = Material::Model;
M model(const Plan &p) {
  M m{1};
  m[0] = {p.x, 0., 0.};
  m[1] = {p.y, 0., 0.};
  m[3] = {p.origin, 1.};
  return m;
}
// Project the upper silhouettes of solid furnishings onto the receiving
// floor. Both contact and lighting use the same fitted, local envelopes.
LightVolume volume(const Residence &house, const Room &room, Vec bulb,
                   float detail) {
  auto &d = room.clear;
  LightVolume result;
  size_t count{};
  if (detail > 0.)
    for (auto &box : house.furniture) {
      auto mid = box.center();
      if (glm::any(glm::lessThan(mid, d.lo)) ||
          glm::any(glm::greaterThan(mid, d.hi)) || box.hi.z >= bulb.z)
        continue;
      result.rectangles[count] = {Point(mid - bulb), Point(box.size()) * .5};
      result.heights[count / 4][count % 4] = float(box.hi.z - d.lo.z);
      if (++count == result.rectangles.size())
        break;
    }
  result.offsetCountWeight = {Point(d.center() - bulb), float(count), detail};
  return result;
}

// One portal per luminaire. Room lights spill into the hall, the front
// hall lights spill onto the porch and the two porch fixtures face inward.
void doorway(LightVolume &v, const Plan &p, const State *state, Use use,
             Vec bulb, Id sourceRoom) {
  auto it = sourceRoom ? std::ranges::find(p.doors, sourceRoom, &Door::to)
                       : p.doors.begin();
  if (it == p.doors.end())
    return;
  const auto &door = *it;
  auto box = door.passage();
  auto center = Point(box.center());
  auto normal = Point{0., sourceRoom ? -1. : 1.};
  double depth = p.thickness;
  if (door.from) {
    depth = partitionThickness;
    normal = {center.x > bulb.x ? 1. : -1., 0.};
    center.x += normal.x * (depth - box.size().x) * .5;
  } else
    center.y = depth * .5;
  double width = box.size()[door.from ? 1 : 0];
  v.doorway = {center - Point(bulb), normal * (.5 * width)};
  auto q = state ? state->doors[size_t(it - p.doors.begin())]
                 : double(initiallyOpen(p, door));
  auto slab = door.panel();
  Point a(slab.center()), b(a);
  unsigned axis = door.from ? 1 : 0;
  a[axis] = slab.lo[axis];
  b[axis] = slab.hi[axis];
  v.leaf = {door.rotate(a, q) - Point(bulb), door.rotate(b, q) - Point(bulb)};
  bool glazed = !door.from && use != Use::House && use != Use::Apartment;
  v.reveal = {box.lo.z - bulb.z, box.hi.z - bulb.z, depth * .5,
              glazed ? width * .5 - .192 : 0.};
  auto room = sourceRoom ? door.from : door.to;
  if (room) {
    auto &bounds = std::ranges::find(p.rooms, room, &Room::id)->clear;
    v.adjacent = {Point(bounds.center() - bulb), Point(bounds.size()) * .5};
  } else
    v.adjacent = {center.x - bulb.x, -1.35 - bulb.y, 1.64, 1.35};
}
void submitParts(Frame &f, const std::shared_ptr<const Mesh> &m, const M &matrix,
                 std::span<const Material> materials, Coverage coverage, bool shadow) {
  // Cull sub-quantum slivers before entering the dedicated shader. An
  // empty prefix would otherwise pack as -0.0, the full-coverage marker.
  auto interval = [](float x) { return std::round(x * 2047.f) / 2047.f; };
  coverage.lower = interval(coverage.lower);
  coverage.upper = interval(coverage.upper);
  if (!m || m->indices.empty() || coverage.empty())
    return;
  auto first = f.draws.size();
  submitInstance(f, {m, {}}, matrix, materials, shadow);
  for (size_t i = first; i < f.draws.size(); ++i)
    f.draws[i].coverage = coverage;
}
void submit(Frame &f, const std::shared_ptr<const Mesh> &m, const M &matrix,
            const Material &material, Coverage coverage = {}, bool shadow = true) {
  submitParts(f,m,matrix,{&material,1},coverage,shadow);
}
} // namespace

void HomeScene::Resident::unload() {
  roof.reset();
  panels.clear();
  details.clear();
  levels.clear();
  windowTravel.clear();
  fitted = false;
}
void HomeScene::building(Frame &frame, Neighborhood &game, const Address &lot,
                         Resident &cache, float weight, double distance,
                         int cut, double seconds, std::optional<Id> planetPlace) {
  auto &b = *lot.building;
  auto &house = game.residence(b.id);
  auto &p = house.plan;
  auto &states = game.session().homes;
  auto state = states.find(b.id);
  auto *s = state == states.end() ? nullptr : &state->second;
  if (!cache.fitted) {
    auto roof=buildingCover(b,planetPlace);
    if (planetPlace) finishBuildingMesh(roof,b,*planetPlace);
    cache.roof = std::make_shared<Mesh>(std::move(roof));
    cache.levels.resize(p.levels.size());
    cache.panels.resize(p.doors.size());
    cache.details.resize(p.levels.size());
    cache.fitted = true;
  }
  const auto transform = model(p);
  auto translated = [&](Vec delta) {
    return glm::translate(transform, V(delta));
  };
  Material mat;
  mat.model = Model::Interior;
  Material clear = mat;
  clear.model = Model::Glass;
  Coverage coverage{0, weight};
  if (cut < 0) {
    submit(frame, cache.roof, M(1), planetPlace ? Material{} : mat, coverage);
    submit(frame, game.frontage(b.id), transform, mat, coverage);
  }
  auto detail =
      cut >= 0 ? 1.f : 1.f - glm::smoothstep(8.f, 14.f, float(distance));
  if (detail > 0.)
    house.fit();
  auto e = p.local(Vec(frame.eyeWorld));
  auto porchLights = [&](const Shell &ground) {
    if (cut >= 0 || !p.powered)
      return;
    // Porch light responds to the same local solar position as the sky.
    float dusk = 1.f - glm::smoothstep(-.08f, .21f, frame.light.direction.z);
    if (dusk > 0.f) {
      // The facade's mask already fades these lamps. Attenuate spill
      // only at the tail and give a porch facing the street priority over
      // bulbs behind walls. Withdraw from the light budget before sunrise.
      auto active = glm::smoothstep(0.f, .15f, weight);
      auto rank = [&](Vec fixture) {
        return .30 * glm::distance(e, fixture) + .65 * std::max(0., e.y) +
               20. * (1. - active * glm::smoothstep(.0f, .24f, dusk));
      };
      LightVolume porch;
      if (ground.sconce) {
        auto sconce = *ground.sconce;
        auto center = p.world(sconce);
        porch.offsetCountWeight = {0.f, -1.28f, 0.f, 0.f};
        doorway(porch, p, s, b.use, sconce, 0);
        lamps_.push_back({{{V(center), 3.95f},
                           {1.f, .64f, .33f, dusk * active * 4.6f},
                           {p.x, 0., -3.},
                           {2.3f, 1.69f, b.base - .45, b.base + 2.46}},
                          porch,
                          rank(sconce)});
      }
      auto lens = porchBulb(p);
      // Limit spill to the outer reveal even on thick masonry walls.
      auto edge = float(p.thickness - lens.y);
      porch.offsetCountWeight = {0.f, edge - 1.54f, 0.f, 0.f};
      doorway(porch, p, s, b.use, lens, 0);
      lamps_.push_back({{{V(p.world(lens)), 4.4f},
                         {1.f, .718f, .458f, dusk * active * 6.9f},
                         {p.x, 0., -3.},
                         {1.52f, 1.54f, b.base - .45, b.base + lens.z + .02}},
                        porch,
                        rank(lens)});
    }
  };
  auto pane = [&](const std::shared_ptr<const Mesh> &mesh, const M &matrix,
                  Coverage mask) {
    auto first = frame.draws.size();
    submit(frame, mesh, matrix, clear, mask, false);
    for (auto i = first; i < frame.draws.size(); ++i)
      glass_.push_back(std::move(frame.draws[i]));
    frame.draws.resize(first);
  };
  for (unsigned k = 0; k < p.levels.size(); ++k) {
    if (cut >= 0 && int(k) != cut)
      continue;
    auto &asset = cache.levels[k];
    if (!asset)
      asset = std::make_shared<Shell>(buildShell(p, b, k));
    auto share = [&](const Mesh &m) {
      return std::shared_ptr<const Mesh>(asset, &m);
    };
    submit(frame, share(asset->structure), transform, mat, coverage);
    submit(frame, share(asset->fittings), transform, mat, coverage);
    if (!k) {
      porchLights(*asset);
      auto press = game.bellPress(b.id);
      Material button = mat;
      button.emissive = V(.302f, .154f, .043f) * float(press);
      submit(frame, share(asset->bell), translated({0., press * bellTravel, 0.}),
             button, coverage);
    }
    if (cut < 0)
      submit(frame, share(asset->ceiling), transform, mat, coverage);
    const auto &bounds = p.levels[k].inside;
    double dz = std::abs(e.z - std::clamp(e.z, bounds.lo.z, bounds.hi.z));
    // The galleries have a direct line of sight to all storeys through
    // the void. Keep their doors, furnishings and garden visible together.
    float levelWeight =
        cut >= 0 || p.levels[k].court ? detail
                 : detail * (1.f - glm::smoothstep(5.f, 8.f, float(dz)));
    if (levelWeight > 0.) {
      auto &trim = cache.details[k];
      if (!trim)
        trim = std::make_shared<Mesh>(architecturalDetails(p, b, k));
      submit(frame, trim, transform, mat, {0.f, weight * levelWeight});
      for (size_t i = 0; i < p.rooms.size(); ++i)
        if (p.rooms[i].floor == k) {
          auto &mesh = house.rooms[i];
          Coverage mask{0.f, weight * levelWeight};
          if (mesh && mesh->subsets.size() == 2) {
            auto first = frame.draws.size();
            submitParts(frame,mesh,transform,std::array{mat,clear},mask,true);
            if (frame.draws.size() == first) continue;
            auto &screen=frame.draws.back();
            screen.castsShadow=false;
            if (screen.visible) glass_.push_back(std::move(screen));
            frame.draws.pop_back();
          } else {
            submit(frame, mesh, transform, mat, mask);
          }
        }
    }
    for (auto &l : asset->lamps) {
      auto room = std::ranges::find(p.rooms, l.room, &Room::id);
      auto i = room - p.rooms.begin();
      bool lit = s ? s->lights[i] : p.powered;
      if (cut < 0) {
        Material bulb = mat;
        if (lit)
          bulb.emissive = {3.9, 2.68, 1.39};
        submit(frame, lamp_, translated(l.bulb), bulb, coverage, false);
      }
      if (!lit)
        continue;
      auto center = p.world(l.bulb);
      auto &d = room->clear;
      // The light and fragment positions are in survey metres. Local XY axes
      // describe the room section, vertical limits include the foundation.
      auto half = Point(d.size()) * .5;
      // Measure to the room first, then the emitter. Walking through a
      // doorway should not reorder the light budget in one frame.
      auto rank = glm::distance(e, glm::clamp(e, d.lo, d.hi)) +
                  .18 * glm::distance(e, l.bulb) + 4. * (1. - weight);
      auto fixture = volume(house, *room, l.bulb, levelWeight);
      if (cut < 0)
        doorway(fixture, p, s, b.use, l.bulb, l.room);
      lamps_.push_back({{{V(center), l.radius},
                         {1.f, .758f, .528f, l.intensity * weight},
                         {p.x, 0., -3.},
                         {half, p.origin.z + d.lo.z, p.origin.z + d.hi.z}},
                        fixture,
                        rank});
    }
    pane(share(asset->panes), transform, coverage);
    for (auto &leaf : asset->sliders) {
      auto i = std::ranges::find(p.windows, leaf.window, &Window::id) -
               p.windows.begin();
      double open = (s && s->windows[i]) ? 1. : 0.;
      auto [it, created] = cache.windowTravel.try_emplace(leaf.window, open);
      auto &q = it->second;
      if (!created)
        q += std::clamp(open - q, -seconds * 1.9, seconds * 1.9);
      auto slider = translated(leaf.travel * glm::smoothstep(0., 1., q));
      submit(frame, share(leaf.rim), slider, mat, coverage);
      pane(share(leaf.glass), slider, coverage);
    }
  }
  for (size_t i = 0; i < p.doors.size(); ++i) {
    auto &d = p.doors[i];
    if (cut >= 0 && std::abs(d.closed.lo.z - p.levels[cut].inside.lo.z) > .001)
      continue;
    double dz = std::abs(e.z - std::clamp(e.z, d.closed.lo.z, d.closed.hi.z));
    float factor = d.from && cut < 0 && !p.levels.front().court
                       ? detail * (1.f - glm::smoothstep(5.f, 8.f, float(dz)))
                       : 1.f;
    if (factor <= 0.f)
      continue;
    auto &leaf = cache.panels[i];
    if (!leaf)
      leaf = std::make_shared<DoorLeaf>(buildDoor(d, b.designKey(), b.use));
    bool locked = !d.from && s && s->locked();
    auto pose =
        doorPose(d, s ? s->doors[i] : double(initiallyOpen(p, d)),
                 locked ? s->deadbolt : 0., locked ? game.rattle(b.id) : 0.);
    auto part = [&](const Mesh &m, const M &matrix) {
      submit(frame, std::shared_ptr<const Mesh>(leaf, &m), transform * matrix,
             mat, {0.f, weight * factor});
    };
    part(leaf->panel, pose.panel);
    part(leaf->levers, pose.levers);
    part(leaf->latch, pose.latch);
    if (!d.from) {
      part(leaf->thumbturn, pose.thumbturn);
      if (locked)
        part(leaf->deadbolt, pose.deadbolt);
    }
    if (!leaf->glass.indices.empty())
      pane(std::shared_ptr<const Mesh>(leaf, &leaf->glass),
           transform * pose.panel, {0.f, weight * factor});
  }
}

void HomeScene::draw(Frame &frame, Neighborhood &game, double seconds,
                     Id inspect, int floor, double range, std::optional<Id> planetPlace) {
  if (!lamp_)
    lamp_ = std::make_shared<Mesh>(diffuser());
  glass_.clear();
  lamps_.clear();
  // Compare projected angular sizes with the normal 67 degree walk lens.
  // The circular image occupies .936 of the short axis. Keep resident
  // leases on physical distance so releasing the viewer cannot thrash them.
  float distanceScale =
      std::max(1.f, frame.equidistantHalfAngle /
                        (.936f * std::tan(glm::radians(33.5f))));
  for (auto &[id, lot] : game.lots()) {
    if (inspect && id != inspect)
      continue;
    double d = lot.distance(Point(frame.eyeWorld));
    if (!inspect && d > range) {
      if (meshes_.erase(id))
        game.release(id);
      continue;
    }
    auto &entry = meshes_[id];
    float fit =
        inspect ? 1.f
                : 1.f - glm::smoothstep(14.f, 23.f, float(d) * distanceScale);
    if (fit > 0. && !game.residence(id).plan.levels.empty()) {
      building(frame, game, lot, entry, fit, d, inspect ? floor : -1, seconds, planetPlace);
    } else {
      fit = 0;
      if (entry.fitted && d > 25.) {
        entry.unload();
        game.release(id);
      }
    }
    if (fit < 1.f) {
      auto &states = game.session().homes;
      auto it = states.find(id);
      auto *current = it == states.end() ? nullptr : &it->second;
      // Publish the geometry together with the controls it represents.
      // Unvisited addresses have a closed entrance and default switches.
      if (!entry.shell || !entry.exterior.matches(current)) {
        StreetState controls;
        if (current)
          controls = {current->doors.at(0), current->lights, current->windows};
        auto &plan = game.residence(id).plan;
        auto &b = *lot.building;
        auto exterior = plan.levels.empty()
            ? (planetPlace ? buildingMesh(b,true,*planetPlace) : buildingMesh(b,true))
            : streetShell(plan,b,controls,planetPlace);
        if (planetPlace && !plan.levels.empty()) finishBuildingMesh(exterior,b,*planetPlace);
        entry.shell = std::make_shared<Mesh>(std::move(exterior));
        entry.exterior = std::move(controls);
        if (!entry.fitted && d >= 23.)
          game.release(id);
      }
      submit(frame, entry.shell, M(1), {}, {fit, 1.f});
    }
  }
  std::ranges::sort(lamps_, {}, &Source::distance);
  frame.lights.clear();
  frame.volumes.clear();
  for (auto &l : lamps_) {
    if (frame.lights.size() >= 16)
      break;
    if (lamps_.size() > 16)
      l.light.colorIntensity.w *=
          float(glm::smoothstep(0., 1.65, lamps_[16].distance - l.distance));
    frame.lights.push_back(l.light);
    frame.volumes.push_back(l.volume);
  }
  std::stable_sort(glass_.begin(), glass_.end(), [&](auto &a, auto &b) {
    auto depth = [&](const Draw &d) {
      auto &q = d.mesh->bounds;
      auto c = V(d.model * glm::vec4((q.minimum + q.maximum) * .5f, 1));
      return glm::distance(c, frame.eyeWorld);
    };
    return depth(a) > depth(b);
  });
  frame.draws.insert(frame.draws.end(), glass_.begin(), glass_.end());
}
} // namespace omg::city::home
