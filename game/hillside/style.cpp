#include "game/hillside/style.hpp"
#include "engine/hillside/furnish/layout.hpp"
#include "engine/hillside/housing_plan.hpp"
#include "engine/settlement/model.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <span>
#include <stdexcept>

namespace omg::hillside {
namespace {
constexpr double pi = std::numbers::pi;
constexpr auto terraceId = std::numeric_limits<std::uint32_t>::max();
constexpr double gap = .018;
using V = glm::dvec2;
V xy(Point p) { return {p.x, p.y}; }
V front(double a) { return {-std::sin(a), std::cos(a)}; }
V right(V f) { return {f.y, -f.x}; }
double extent(const Box &b, V n) {
  const auto f = front(b.yaw);
  return std::abs(glm::dot(n, right(f))) * b.half.x +
         std::abs(glm::dot(n, f)) * b.half.y;
}
bool overlap(const Box &a, const Box &b, double margin = 0) {
  if (std::abs(a.center.z - b.center.z) >= a.half.z + b.half.z - 1e-7)
    return false;
  const auto f = front(a.yaw), g = front(b.yaw);
  for (auto axis : {f, right(f), g, right(g)})
    if (std::abs(glm::dot(xy(a.center) - xy(b.center), axis)) >=
        extent(a, axis) + extent(b, axis) + margin - 1e-7)
      return false;
  return true;
}

struct Asset {
  const char *name;
  double w, d, h;
  bool solid = true;
};
Prop place(const Room &r, V center, double yaw, Asset a, double above = 0.) {
  const double z = r.center.z - r.half.z + above + a.h * .5;
  return {{{center.x, center.y, z}, {a.w / 2, a.d / 2, a.h / 2},
           yaw, a.name, a.solid, false},
          a.name, r.level, r.id};
}
bool bounds(const Room &r, const Box &b, double margin) {
  const auto delta = glm::abs(xy(b.center) - xy(r.center));
  return delta.x + extent(b, {1, 0}) + margin <= r.half.x + 1e-7 &&
         delta.y + extent(b, {0, 1}) + margin <= r.half.y + 1e-7;
}

struct Space {
  const Room &r;
  layout::Room room;
  std::vector<Box> reserves;
  std::vector<Prop> chosen;
  explicit Space(const Room &a, const SceneData &scene)
      : r(a), room{a.center.x, a.center.y, a.half.x * 2, a.half.y * 2,
                  a.center.z - a.half.z, a.role, {}} {
    // Reserve both possible swing directions. The clear room boundary is
    // 75/100 mm from the mid-plane that carries the portal.
    for (const auto &p : scene.portals) {
      if (p.level != r.level)
        continue;
      const double depth = p.kind == DoorKind::Entry ? 1.23 : 1.;
      const auto c = xy(p.center), n = xy(p.inward);
      const auto half = glm::abs(n) * depth +
                        glm::abs(right(n)) * (p.width * .5 + .06);
      reserves.push_back({{c.x, c.y, p.center.z + 1.2},
                          {half.x, half.y, 1.2}, 0, {}});
      const V delta = xy(r.center) - c;
      const auto in = glm::dot(delta, n) > 0 ? n : -n;
      const double edge = glm::dot(glm::abs(n), xy(r.half));
      const double wall = std::abs(glm::dot(delta, n)) - edge;
      if (std::abs(wall) > .211 ||
          std::abs(glm::dot(delta, right(n))) + p.width * .5 >
              glm::dot(glm::abs(right(n)), xy(r.half)) + 1e-6)
        continue;
      const V gate = c + in * wall;
      room.doors.push_back({gate.x, gate.y, in.x, in.y, p.width});
    }
  }
  bool feasible(const Prop &p) const {
    if (!bounds(r, p.box, gap))
      return false;
    for (const auto &g : reserves)
      if (overlap(p.box, g))
        return false;
    for (const auto &other : chosen)
      if (overlap(p.box, other.box, gap))
        return false;
    return true;
  }
  bool navigable() const {
    std::vector<layout::Item> items;
    for (const auto &p : chosen) {
      const auto &b = p.box;
      const auto f = front(b.yaw);
      items.push_back({-1, -1, b.center.x, b.center.y, room.z,
                       b.half.x * 2, b.half.y * 2, b.half.z * 2, f.x, f.y,
                       !b.solid});
    }
    const auto v = layout::clearance(room, items);
    return v.ok && v.reached >= 12;
  }
};

struct Candidate {
  Asset item;
  // Optional second asset that faces the first; their pivots stay paired.
  Asset mate{};
  double spacing{};
};

bool furnish(Space &s, std::span<const Candidate> items) {
  if (items.empty())
    return s.navigable();
  const auto &[a, mate, spacing] = items.front();
  const auto &r = s.r;
  const auto old = s.chosen.size();
  for (int face : {0, 1, 3, 2}) {
    double yaw = face * (pi / 2.);
    auto f = front(yaw);
    auto depth = glm::dot(glm::abs(f), xy(r.half));
    auto width = glm::dot(glm::abs(right(f)), xy(r.half));
    if (depth < a.d * .5 + gap || width < a.w * .5 + gap)
      continue;
    if (a.h > 1.2 && face == 0 && r.level == 0)
      continue; // preserve front glazing
    for (double k : {0., -.99, .99, -.5, .5}) {
      const auto c = xy(r.center) - f * (depth - a.d * .5 - .024) +
                     right(f) * ((width - a.w * .5 - .024) * k);
      auto first = place(r, c, yaw, a);
      if (!s.feasible(first))
        continue;
      s.chosen.push_back(first);
      if (mate.name) {
        auto second = place(r, c + f * spacing, yaw + pi, mate);
        if (!s.feasible(second)) {
          s.chosen.resize(old);
          continue;
        }
        s.chosen.push_back(second);
      }
      if (furnish(s, items.subspan(1)))
        return true;
      s.chosen.resize(old);
    }
  }
  return false;
}

void flex(SceneData &scene, const Room &r) {
  const auto role = preset(scene.seed, r.id);
  Space s(r, scene);
  // Try full-size product families first. Smaller rooms get actual compact
  // products, not a uniformly shrunk room or a relaxed collision threshold.
  for (int size = 0; size < 3 && s.chosen.empty(); ++size) {
    const bool small = size > 0, tiny = size == 2;
    std::vector<Candidate> group;
    switch (role) {
    case FlexRoomPreset::Study:
      group = {{{"desk", small ? .87 : 1.25, small ? .44 : .58, .76},
                {"dining_chair", .44, .46, .86}, small ? .50 : .60},
               {{"bookcase", tiny ? .44 : .79, .28, 1.86}}};
      if (tiny)
        group[0].mate = {};
      break;
    case FlexRoomPreset::HomeGym:
      group = {{{"yoga_mat", small ? 1.48 : 1.8, .61, .009, false}},
               {{"dumbbell_rack", small ? .61 : .92, tiny ? .28 : .34, .68}},
               {{"mirror", small ? .4 : .55, .045, 1.94, false}}};
      break;
    case FlexRoomPreset::Storage:
      group = {{{"storage_rack", small ? .86 : 1.32, .41, 1.92}},
               {{"storage_boxes", small ? .38 : .6, .37, .51}}};
      break;
    case FlexRoomPreset::Lounge:
      group = {{{"accent_chair", small ? .61 : .76, small ? .61 : .78, .89},
                {"low_table", small ? .48 : .69, .38, .39}, small ? .66 : .89},
               {{"floor_lamp", .28, .28, 1.73}}};
      break;
    }
    if (furnish(s, group))
      break;
  }
  if (s.chosen.empty())
    return; // Preserve a previously validated layout if the room cannot fit.
  if (role == FlexRoomPreset::Study || role == FlexRoomPreset::Lounge) {
    const auto &base = s.chosen.front().box;
    // Flush textile layer under the chair: neither a step nor a collider.
    const auto center = xy(base.center) + front(base.yaw) * .38;
    for (double w : {1.38, 1.05, .83, .64}) {
      const auto rug = place(r, center, base.yaw, {"rug", w, .91, .012, false});
      if (bounds(r, rug.box, gap)) {
        s.chosen.push_back(rug);
        break;
      }
    }
  }
  std::erase_if(scene.props, [&](const auto &p) { return p.room == r.id; });
  scene.props.insert(scene.props.end(), s.chosen.begin(), s.chosen.end());
}

void terrace(SceneData &scene, StylePack pack) {
  const auto door = std::ranges::find(scene.portals, DoorKind::Terrace,
                                      &Portal::kind);
  if (door == scene.portals.end())
    throw std::invalid_argument("terrace missing slider");
  const auto c = scene.terrace, h = scene.terraceHalf;
  Room r{{c.x, c.y, c.z + 1.425}, {h.x - .1, h.y - .1, 1.425},
         home::FLEX, 1, terraceId};
  Space s(r, scene);
  const V outward = -xy(door->inward), across = right(outward);
  const double wide = glm::dot(glm::abs(across), xy(r.half));
  const double deep = glm::dot(glm::abs(outward), xy(r.half));
  const auto origin = xy(c);
  const auto sign = glm::dot(xy(door->center) - origin, across) < 0 ? 1. : -1.;
  const auto longEnd = across * sign;
  const double yaw = std::atan2(-outward.x, outward.y);
  // Place cafe set at the far end, leaving an uninterrupted central aisle
  // up to the table and a fully clear bay on both sides of the slider.
  auto add = [&](Asset a, double x, double y, double angle, double z = 0.) {
    auto prop = place(r, origin + longEnd * x + outward * y, yaw + angle, a, z);
    if (s.feasible(prop)) {
      s.chosen.push_back(prop);
      return true;
    }
    return false;
  };
  const auto table = wide - 1.68;
  add({"patio_table", .74, .74, .755}, table, .11, 0);
  for (double side : {-1., 1.})
    add({"patio_chair", .53, .56, .87}, table + side * .78, .11,
        side * sign * pi / 2.);
  const double stand = table + .18;
  if (add({"parasol", .29, .29, 2.06}, stand, -.55, 0))
    add({"canopy", 1.64, 1.64, .39, false}, stand, 0, 0, 2.06);
  add({"planter", .42, .42, 1.12}, wide - .30, deep - .31, 0);
  add({"planter", .51, .51, 1.33}, -wide + .32, -deep + .33, 0);
  if (pack == StylePack::CoastalVilla)
    add({"lounger", .66, 1.83, .86}, -wide + 1.37, .26, -sign * pi / 2.);
  if (!s.navigable())
    throw std::runtime_error("terrace furniture obstructs access on seed " + std::to_string(scene.seed));
  scene.props.insert(scene.props.end(), s.chosen.begin(), s.chosen.end());
}

enum class Socket { Table, Ceiling, Wall };
void decorate(SceneData &scene) {
  auto attach = [&](Prop p, Socket site) {
    for (const auto &other : scene.props)
      if (overlap(p.box, other.box))
        return false;
    if (site == Socket::Wall) {
      for (const auto &pane : scene.shell)
        if (pane.material == "glazing" || pane.material == "trim") {
          auto box = pane;
          box.half.x += .14;
          box.half.y += .14;
          if (overlap(p.box, box))
            return false;
        }
      for (const auto &g : scene.portals) {
        const V eye = xy(p.box.center) - xy(g.center);
        const V n = xy(g.inward);
        if (g.level == p.level && std::abs(glm::dot(eye,n)) < .20 &&
            std::abs(glm::dot(eye,right(n))) < g.width*.5 + p.box.half.x + .04)
          return false;
      }
    }
    scene.props.push_back(std::move(p));
    return true;
  };
  const auto size = scene.props.size();
  for (std::size_t i = 0; i < size; ++i) {
    const auto p = scene.props[i];
    const auto &b = p.box;
    auto top = [&](Asset a, double x = 0., double y = 0.) {
      const auto f = front(b.yaw);
      const V at = xy(b.center) + right(f)*x + f*y;
      Room supporting{{at.x, at.y, b.center.z + b.half.z}, {}, 0, p.level, p.room};
      if (std::abs(x)+a.w*.5 < b.half.x && std::abs(y)+a.d*.5 < b.half.y)
        attach(place(supporting, at, b.yaw, a), Socket::Table);
    };
    if (p.asset == "desk") {
      top({"table_lamp", .22, .22, .385, false}, -.66*b.half.x);
      top({"books", .28, .20, .24, false}, .62*b.half.x);
      top({"journal", .17, .22, .03, false});
    } else if (p.asset == "nightstand")
      top({"table_lamp", .24, .24, .376, false});
    else if (p.asset == "coffee_table" || p.asset == "low_table") {
      top({"journal", .22, .24, .035, false}, -.35*b.half.x);
      top({"cup", .126, .085, .082, false}, .46*b.half.x);
    } else if (p.asset == "dining_table" || p.asset == "patio_table") {
      for (double side : {-1.,1.})
        top({"setting", .32, .28, .082, false}, side*b.half.x*.51);
      if (p.asset == "dining_table")
        top({"fruit", .25, .25, .17, false});
    } else if (p.asset == "kitchen_counter")
      top({"tap", .16, .25, .332, false}, -.54*b.half.x, -.4*b.half.y);
  }
  for (const auto &r : scene.rooms) {
    if (r.role == home::STAIRWELL)
      continue;
    const auto h = r.role == home::LIVING_DINING ? .44 : .19;
    attach(place(r, xy(r.center), 0., {"pendant", .39,.39,h,false},
                 2*r.half.z-h), Socket::Ceiling);
    if (r.role != home::LIVING_DINING && r.role != home::MASTER_BEDROOM &&
        r.role != home::BEDROOM_2 && r.role != home::FLEX)
      continue;
    for (int face : {2, 1, 3, 0}) {
      const double yaw = face*pi/2.;
      const auto n = front(yaw);
      const double hw = glm::dot(glm::abs(right(n)), xy(r.half));
      const double hd = glm::dot(glm::abs(n), xy(r.half));
      bool hung = false;
      for (double shift : {0., -.55, .55}) {
        const auto c = xy(r.center) - n * (hd-.018) + right(n) * (hw-.51)*shift;
        auto art = place(r, c, yaw, {"artwork", .93,.036,.69,false}, 1.27);
        if (bounds(r, art.box, 0.) && attach(art, Socket::Wall)) {
          hung = true;
          break;
        }
      }
      if (hung)
        break;
    }
  }
}
} // namespace

FlexRoomPreset preset(std::uint64_t seed, std::uint32_t room) {
  return static_cast<FlexRoomPreset>(city::derive(seed, 32, room) % 4);
}

void dress(SceneData &scene, StylePack pack) {
  for (const auto &r : scene.rooms)
    if (r.role == home::FLEX)
      flex(scene, r);
  terrace(scene, pack);
  decorate(scene);
}
} // namespace omg::hillside
