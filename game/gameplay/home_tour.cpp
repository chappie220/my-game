#include "game/gameplay/home_tour.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace omg::city::home {
namespace {
// Stay on the straight part of the opposite sidewalk. The turn must
// actually take the fitted building out of residency before we come back.
struct StreetVisit {
  Point opposite, turn;
};

StreetVisit alongStreet(const Neighborhood &game, const Plan &p) {
  auto &road = game.approachRoad();
  auto &lot = game.lots().at(p.building);
  auto local = [&](Point point) { return Point(p.local(Vec(point, 0.))); };
  auto half = road.width * .5;
  for (size_t i = 1; i < road.line.size(); ++i) {
    auto a = road.line[i - 1], b = road.line[i];
    double length = glm::distance(a, b);
    if (length < road.width)
      continue;
    auto direction = (b - a) / length;
    double station = glm::dot(game.sidewalk() - a, direction);
    auto axis = a + station * direction;
    auto inward = game.sidewalk() - axis;
    if (station < 0. || station > length ||
        std::abs(glm::length(inward) - half) > .9 ||
        glm::dot(inward, p.y) < half * .7)
      continue;
    auto opposite = axis - glm::normalize(inward) * (half - .68);
    // Prefer the longer arm and leave room at the junction. Short blocks
    // and bends can have no unobstructed side of sufficient length.
    double first = station < length * .5 ? 1. : -1.;
    for (double sign : {first, -first}) {
      auto available = (sign > 0. ? length - station : station) - half;
      for (double walk = 0.; walk <= available; walk += .25) {
        auto q = opposite + direction * (walk * sign);
        if (game.nearest(q) || !std::isfinite(game.streetHeight(q)))
          break;
        if (lot.distance(q) >= 27. && walk > 0.)
          return {local(opposite), local(q)};
      }
    }
  }
  throw std::invalid_argument("no long straight frontage at this address");
}

struct WindowVisit {
  Point turn, target;
  Id pane;
};

WindowVisit approachWindow(Residence &home, const Room &room, Id door,
                           Point start) {
  home.fit();
  auto &p = home.plan;
  std::vector<double> openings;
  openings.reserve(p.doors.size());
  for (auto &leaf : p.doors)
    openings.push_back(double(leaf.id == door || initiallyOpen(p, leaf)));
  Collision c{p, home.furniture, openings, {}};
  // Probe both legs against the actual furniture and open handle. A clear
  // destination alone does not rule out crossing a shelf. A side table may
  // leave only one side of the opening accessible.
  bool operable = false;
  for (auto &pane : p.windows) {
    if (pane.room != room.id || pane.wall || !pane.operable)
      continue;
    operable = true;
    for (double offset : {.94, .72, .55, .42, .32}) {
      Point turn{start.x, room.clear.lo.y + offset};
      auto corner = walk(c, Vec(start, room.clear.lo.z), turn - start);
      if (glm::distance(Point(corner), turn) > .001)
        continue;
      for (double fraction : {.5, .25, .75}) {
        auto x = std::lerp(pane.opening.lo.x, pane.opening.hi.x, fraction);
        Point target{x, turn.y};
        auto end = walk(c, corner, target - turn);
        if (glm::distance(Point(end), target) <= .001)
          return {turn, target, pane.id};
      }
    }
  }
  if (!operable)
    throw std::invalid_argument("room has no operable street window");
  throw std::runtime_error("access to the street window is obstructed");
}
} // namespace

bool Tour::supports(std::string_view destination) {
  constexpr std::string_view names[]{
      "home",     "living", "window",    "lights-out",   "upstairs", "door",
      "entrance", "foyer",  "hardware",  "bedroom-door", "ajar",     "doorstep",
      "peephole", "locked", "thumbturn", "frontage"};
  return std::ranges::find(names, destination) != std::end(names);
}
Tour::Tour(Neighborhood &game, std::string_view destination)
    : address_(game.start()) {
  if (!supports(destination))
    throw std::invalid_argument("unknown walking itinerary");
  auto &p = game.residence(address_).plan;
  auto &pose = game.session();
  auto at = Point(p.local(pose.feet));
  auto street = at;
  auto yaw = pose.yaw, pitch = pose.pitch;
  auto visit = [&](Point q, Point look, double tilt, double pause = 0.,
                   Trigger control = {}) {
    auto face = p.x * look.x + p.y * look.y;
    double angle =
        std::remainder(std::atan2(face.y, face.x) - yaw, 2. * std::numbers::pi);
    double seconds = std::max(
        {pause, glm::distance(q, at) / 1.68, std::abs(angle) / 1.92, .05});
    unsigned ticks = unsigned(std::ceil(seconds * rate));
    path_.push_back(
        {at, q, yaw, pitch, angle, tilt - pitch, last_, ticks, control});
    last_ += ticks;
    at = q;
    yaw += angle;
    pitch = tilt;
  };
  auto &front = p.doors.front();
  auto x = front.closed.center().x;
  Point ahead{0, 1}, back{0, -1};
  Point pavement = Point(p.local(Vec(game.sidewalk(), 0.)));
  Point facade = Point(x, 0.) - street;
  visit(pavement, Point(x, 0.) - pavement, .053);
  visit({x - .21, -2.30}, {.21, 2.48}, -.157);
  if (destination == "entrance")
    return;
  const bool viewer = front.hasViewer(game.lots().at(address_).building->use);
  const bool peephole = destination == "peephole";
  if (peephole && !viewer)
    throw std::invalid_argument("address has no door viewer");
  const bool doorstep = destination == "doorstep" || peephole ||
                        destination == "locked" || destination == "thumbturn";
  const bool frontage = destination == "frontage";
  const bool doorway = destination == "door" || doorstep || frontage;
  if (doorway)
    visit(at, {.21, 2.48}, -.157, .95);
  if (destination == "hardware") {
    visit({x - .12, -.495}, {-.274, .665}, -.656, 1.9);
    return;
  }
  if (doorstep) {
    // Look at the intercom, then the lever. Crack the door first and push it
    // the rest of the way only after seeing the hall through the gap.
    if (p.powered) {
      auto finger = front.bellPosition();
      auto stance = Point(x - .36, -.98);
      auto ring = Point(finger) - stance;
      visit(stance, ring, -.247, 1.34);
      visit(at, ring, -.247, .43);
      visit(at, ring, -.247, 1.18, {front.id, Target::Bell});
    }
    Point handle{-.25, .89};
    visit({x - .12, -.76}, handle, -.554, .94);
    visit(at, handle, -.554, .5);
    visit(at, handle, -.554, .94, {front.id, Target::Door, 3});
    visit({x - .10, -1.41}, {.12, 1.55}, -.22, 1.06);
    visit(at, {.12, 1.55}, -.22, 1.31, {front.id, Target::Door, 6});
  } else {
    visit({x - .10, -1.55}, {.10, 1.55}, -.205, doorway ? 1.04 : .54);
    if (destination == "ajar" || frontage) {
      visit(at, {.10, 1.55}, -.205, 1.45, {front.id, Target::Door, 4});
      if (!frontage)
        return;
      auto view = alongStreet(game, p);
      auto follow = [&](Point q, double pause = 0.) {
        visit(q, Point(x, 0.) - q, .012, pause);
        path_.back().trackEntrance = true;
      };
      auto stance = at;
      visit(pavement, Point(x, 0.) - pavement, .012);
      follow(view.opposite);
      follow(view.turn);
      follow(view.turn, .75);
      follow(view.opposite);
      follow(pavement);
      visit(stance, {.10, 1.55}, -.205);
      visit(at, {.10, 1.55}, -.205, 1.9, {front.id, Target::Door, 5});
    } else
      visit(at, {.10, 1.55}, -.205, doorway ? 1.9 : 1.04,
            {front.id, Target::Door});
  }
  visit({x, .63}, ahead, -.075);
  // Step to the latch side, out of the leaf's sweep, before pulling it shut.
  auto clear = Point(x - .42, 1.15);
  auto lookDoor = Point(x, .18) - clear;
  visit(clear, ahead, -.05);
  visit(at, lookDoor, -.29);
  visit(at, lookDoor, -.29, doorway ? 1.66 : 1.04, {front.id, Target::Door});
  if (doorstep && !peephole) {
    // Come in close to turn the inside knob, then try the lever while
    // the deadbolt is seated. The lock must not move with the handle.
    auto here = Point(x - .25, p.thickness + .397);
    Point knob = Point(front.cylinder()) - here;
    Trigger bolt{.id = front.id, .type = Target::Door, .bolt = true};
    visit(here, knob, -.949, 1.03);
    visit(at, knob, -.949, .48);
    if (destination == "thumbturn")
      return;
    visit(at, knob, -.949, .77, bolt);
    if (destination == "locked")
      return;
    visit(at, knob, -.949, .84, {front.id, Target::Door});
    visit(at, knob, -.949, .65, bolt);
  }
  if (doorstep && viewer) {
    visit({x, p.thickness + .48}, back, -.091, 1.18);
    visit(at, back, -.091, .44);
    visit(at, back, -.091, 2.31, {.lookThrough = true});
    if (peephole)
      return;
    visit(at, back, -.091, .71);
  }
  if (doorway) {
    // Short lots have a balustrade directly behind the viewer. Use only
    // the space in front of it, including clearance for the player's body.
    double depth =
        p.stairs.empty()
            ? 2.21
            : std::clamp(p.stairs.front().well.lo.y - .44, clear.y, 2.21);
    Point facing{.12, p.thickness - depth};
    visit({x - .12, depth}, facing, -.217, 1.2);
    visit(at, facing, -.217, .87);
    return;
  }
  visit({x, .66}, ahead, -.095);
  if (destination == "foyer")
    return;
  auto roomVisit = [&](unsigned k, bool final) {
    auto door = std::ranges::find_if(p.doors, [&](auto &d) {
      if (!d.from)
        return false;
      auto room = std::ranges::find(p.rooms, d.to, &Room::id);
      return room->floor == k;
    });
    if (door == p.doors.end())
      throw std::logic_error("missing room access");
    auto q = Point(door->closed.center());
    double side = q.x < x ? -1. : 1.;
    auto center = Point(x, q.y);
    Point across{side, .36};
    visit(center, k ? back : ahead, -.06);
    visit(at, {side, 0.}, -.205);
    if (k && destination == "bedroom-door")
      return;
    if (!initiallyOpen(p, *door))
      visit(at, {side, 0.}, -.205, 1.05, {door->id, Target::Door});
    // Leave a clear line behind the jamb and in front of the furniture.
    auto entry = q + Point(.54 * side, 0);
    auto &room = *std::ranges::find(p.rooms, door->to, &Room::id);
    auto vantage = entry;
    vantage.y =
        std::min(q.y, room.clear.center().y + room.clear.size().y * .29);
    Point focus = Point(room.clear.center()) - vantage;
    focus.x = side * std::max(.6, room.clear.size().x - .84);
    visit(entry, across, -.19);
    visit(vantage, focus, -.265, 1.34);
    visit(at, focus, -.265, .76);
    if (destination == "lights-out") {
      if (!p.powered)
        throw std::invalid_argument("address has no power");
      visit(at, focus, -.265, .92, {.light = true});
      return;
    }
    if (destination == "window") {
      auto window =
          approachWindow(game.residence(address_), room, door->id, vantage);
      visit(window.turn, back, -.12);
      visit(window.target, back, .035);
      visit(at, back, .035, 1.45, {window.pane, Target::Window});
      return;
    }
    if (!final) {
      visit(at, focus, -.265, .88, {.light = true});
      visit(at, focus, -.265, .64, {.light = true});
      visit(entry, {side, 0}, -.15, .7);
      visit(center, {side, -.01}, -.12);
    }
  };
  bool upstairs = destination == "upstairs" || destination == "bedroom-door";
  bool firstRoom = destination != "home" && !upstairs;
  roomVisit(0, firstRoom);
  if (firstRoom)
    return;
  if (p.stairs.empty() && upstairs)
    throw std::invalid_argument("address has no second floor");
  if (!p.stairs.empty()) {
    auto &stairs = p.stairs.front();
    auto well = stairs.well;
    double mid = well.center().x;
    double y = well.lo.y - .48, turn = glm::mix(stairs.landing, well.hi.y, .47);
    Point foot{mid + .59, y}, top{mid - .59, y};
    Point right{foot.x, turn}, left{top.x, turn};
    visit(at, ahead, .015);
    visit(foot, ahead, .105);
    visit(right, ahead, .24);
    visit(left, {-1, 0}, -.075);
    visit(at, back, .16);
    visit(top, back, .11);
    roomVisit(1, upstairs);
    if (upstairs)
      return;
    visit(at, ahead, -.12);
    visit(top, ahead, -.37);
    visit(left, ahead, -.52);
    visit(right, {1, 0}, -.27);
    visit(at, back, -.46);
    visit(foot, back, -.37);
  }
  visit({x, 1.15}, back, -.05);
  visit(clear, lookDoor, -.29);
  visit(at, lookDoor, -.29, 1.05, {front.id, Target::Door});
  visit({x, .63}, back, -.09);
  visit({x, -1.55}, back, -.13);
  visit(at, ahead, -.18);
  visit(at, ahead, -.18, 1.06, {front.id, Target::Door});
  visit(pavement, Point(x, 0.) - pavement, .06);
  visit(street, facade, .186);
}
void Tour::advance(Neighborhood &game, unsigned frame, unsigned frames,
                   const Observer &afterTick) {
  if (!frames || frame >= frames)
    throw std::invalid_argument("invalid walking tour frame");
  auto target = frames == 1
                    ? last_
                    : unsigned(std::uint64_t(frame) * last_ / (frames - 1));
  if (target < time_)
    throw std::invalid_argument("cannot rewind live session");
  auto &p = game.residence(address_).plan;
  while (time_ < target) {
    auto &leg = path_.at(leg_);
    auto step = time_ - leg.first;
    double fraction = double(step + 1) / leg.ticks;
    auto alpha = glm::smoothstep(0., 1., fraction);
    auto &pose = game.session();
    double yaw = leg.yaw + leg.turn * alpha;
    // Ramp velocity at the ends of each move without exceeding walking speed.
    double ramp = std::min(.07, .145 * rate / leg.ticks);
    auto distance = [&](double f) {
      return (f < ramp ? .5 * f * f / ramp : f - .5 * ramp) / (1. - ramp);
    };
    auto blend =
        fraction < .5 ? distance(fraction) : 1. - distance(1. - fraction);
    auto desired = glm::mix(leg.start, leg.end, blend);
    if (leg.trackEntrance) {
      auto offset = Point(p.doors.front().closed.center().x, 0.) - desired;
      auto sight = p.x * offset.x + p.y * offset.y;
      yaw = std::atan2(sight.y, sight.x);
    }
    auto delta = desired - Point(p.local(pose.feet));
    auto velocity = (p.x * delta.x + p.y * delta.y) * (rate / 1.82);
    Point forward{std::cos(yaw), std::sin(yaw)};
    Intent in;
    in.move = {glm::dot(velocity, Point(forward.y, -forward.x)),
               glm::dot(velocity, forward)};
    in.turn = std::remainder(yaw - pose.yaw, 2. * std::numbers::pi);
    in.tilt = leg.pitch + leg.tilt * alpha - pose.pitch;
    in.lookThrough = leg.control.lookThrough;
    if (!step) {
      const auto &control = leg.control;
      if (control.lookThrough && !game.viewer())
        throw std::runtime_error("unable to reach the door viewer");
      if (control.id) {
        auto a = game.action();
        if (game.nearby() != p.building || a.target != control.type ||
            (a.target == Target::Window ? p.windows.at(a.index).id
                                        : p.doors.at(a.index).id) != control.id)
          throw std::runtime_error(
              std::format("walk at building {} leg {} cannot reach control {}",
                          p.building, leg_, control.id));
        in.doorNotches = control.notches;
        if (control.bolt && !game.canTurnBolt(a))
          throw std::runtime_error("unable to turn the entrance lock");
        in.bolt = control.bolt;
        in.use = !control.notches && !control.bolt;
      }
      in.light = control.light;
    }
    game.step(in, 1. / rate);
    if (afterTick)
      afterTick(game);
    ++time_;
    if (step + 1 == leg.ticks) {
      auto error = glm::distance(leg.end, Point(p.local(pose.feet)));
      if (error > .07)
        throw std::runtime_error(
            std::format("walk blocked at building {} leg {} by {:.3f}m",
                        p.building, leg_, error));
      ++leg_;
    }
  }
}
} // namespace omg::city::home
