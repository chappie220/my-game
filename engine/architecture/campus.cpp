#include "engine/architecture/campus.hpp"
#include <algorithm>
#include <numbers>
namespace omg::architecture {
StylePack style(Region r) {
  switch (r) {
  case Region::Xiangzhou:
    return {{.64, .74, .75}, {.034, .227, .247},       .26, 5.,
            Profile::Gable,  Condition::WellMaintained};
  case Region::Guangzhou:
    return {{.66, .692, .711}, {.047, .114, .212}, .19, 6.,
            Profile::Stepped,  Condition::Standard};
  case Region::OldDistrict:
    return {{.54, .497, .429},   {.246, .069, .033}, .14, 8.,
            Profile::NorthLight, Condition::Aged};
  case Region::TechPark:
    return {{.847, .865, .857}, {.039, .284, .341}, .32, 4.,
            Profile::Parapet,   Condition::Modern};
  }
  throw std::logic_error("unknown region");
}
Wear exposure(Condition c) {
  constexpr std::array<Wear, 8> levels{{{.04, .06, .028},
                                        {.016, .025, .01},
                                        {.16, .21, .15},
                                        {.39, .46, .27},
                                        {.08, .13, .052},
                                        {.61, .64, .47},
                                        {.25, .4, .12},
                                        {.57, .59, .22}}};
  return levels.at(unsigned(c));
}
namespace {
using enum Program;
using Machine::Press, Machine::Coil, Machine::Transfer, Machine::Station,
    Machine::Lift, Machine::Carrier, Machine::Rack, Machine::Forklift,
    Machine::Pallet, Machine::Tote, Machine::Desks, Machine::Lockers,
    Machine::Canteen, Machine::Lathe, Machine::Compressor, Machine::Cabinet,
    Machine::Mill, Machine::Gauge, Machine::Vessel, Machine::Packing,
    Machine::Refrigeration, Machine::Container, Machine::StockBars,
    Machine::Transformer;
struct Recipe {
  Program program;
  Region region;
  Point entry;
  double direction, width, depth, height;
  std::vector<Unit> units;
};
std::array<Recipe, 8> recipes() {
  using enum Region;
  return {
      {{Program::Welding,
        Guangzhou,
        {0, 0},
        1,
        0,
        0,
        5.8,
        {{Machine::Welding, {0, 15.35}}}},
       {Stamping,
        Guangzhou,
        {3, 33},
        1,
        24,
        20,
        10,
        {{Press, {-5.6, 9}},
         {Coil, {-5.6, 4.2}},
         {Machine::Welding, {4.6, 9.5}},
         {Transfer, {.1, 15.4}},
         {Station, {4.8, 4.6}}}},
       {Assembly,
        Xiangzhou,
        {55, 33},
        1,
        25,
        20,
        8.4,
        {{Lift, {-5.35, 7.9}},
         {Carrier, {4.9, 10}},
         {Lift, {-5.35, 15}},
         {Station, assemblyTerminal},
         {Transfer, {4.9, 15.6}}}},
       {Warehouse,
        TechPark,
        {86, 34},
        1,
        28,
        19,
        11,
        {{Rack, {-10, 10}},
         {Rack, {-5.1, 10}},
         {Rack, {5, 10}},
         {Rack, {10, 10}},
         {Forklift, {2.0, 7}},
         {Pallet, {-2.3, 8}},
         {Tote, {-2.3, 9.72}}}},
       {Office,
        TechPark,
        {-19, 17},
        -1,
        13,
        16,
        7.6,
        {{Desks, {-3.4, 4}},
         {Lockers, {3.45, 6}},
         {Canteen, {-3.25, 11.6}},
         {Desks, {3.34, 11.8}}}},
       {Maintenance,
        OldDistrict,
        {-18.35, 33},
        1,
        13,
        17,
        7.3,
        {{Lathe, {-3.13, 5.5}}, {Cabinet, {3.3, 8}}, {Compressor, {-3.1, 12}}}},
       {Machining,
        OldDistrict,
        {54, 18},
        -1,
        24,
        19,
        8,
        {{Mill, {4.65, 6.1}},
         {Mill, {4.65, 12.1}},
         {Lathe, {-4.85, 6.65}},
         {Gauge, {-4, 12.56}},
         {Transfer, {.22, 16.51}}}},
       {Food,
        TechPark,
        {79, 18},
        -1,
        21.5,
        19,
        7.85,
        {{Vessel, {-4.64, 6.55}},
         {Vessel, {-4.64, 11.65}},
         {Packing, {4.55, 7.6}},
         {Refrigeration, {5, 14}},
         {Vessel, {-8.42, 11.65}}}}}};
}
bool within(Point p, Point half) {
  return glm::all(glm::lessThan(glm::abs(p), half));
}
Hall build(const Recipe &recipe, const Site &site, const city::Snapshot &s,
           Id seed) {
  auto &r = site.rooms[1];
  auto program = recipe.program;
  auto key = city::derive(site.plant.id, 1300, unsigned(program));
  auto mix = city::derive(seed, 1301, key);
  Hall h{};
  h.program = program;
  h.prototype = program == Machining ? Prototype::MachiningPlant
                : program == Food    ? Prototype::ColdChain
                                     : Prototype::AutomotivePlant;
  h.palette = style(recipe.region);
  h.profile = h.palette.roof;
  h.direction = recipe.direction;
  h.entrance = recipe.entry;
  // Place machines, preserve a central operator aisle, then size the shell.
  h.units = recipe.units;
  double width = 0, depth = 0, head = 0;
  for (auto &unit : h.units) {
    auto spec = industry::specification(unit.type);
    width =
        std::max(width, 2 * (std::abs(unit.at.x) + spec.service) + spec.size.x);
    depth = std::max(depth, unit.at.y + spec.size.y * .5 + spec.service);
    head = std::max(head, spec.size.z + 2.);
  }
  h.width = std::max(width + 1., recipe.width);
  h.depth = std::max(depth + .8, recipe.depth);
  h.height = std::max(head, recipe.height);
  auto &b = h.building;
  if (program == Program::Welding) {
    b = *std::ranges::find(s.buildings, r.building, &city::Building::id);
    h.width = r.width;
    h.depth = r.depth;
    h.height = 5.8;
    h.profile = Profile::Parapet;
  } else {
    if (program != Warehouse)
      h.entrance.x += .14 * (int((mix >> 17) % 5) - 2);
    h.width += .125 * (mix % 5);
    h.depth += .125 * ((mix >> 4) % 5);
    h.height += .12 * ((mix >> 7) % 4);
    if (program == Maintenance)
      h.palette.condition = Condition((mix >> 11) % 8);
    if (program == Stamping && (mix & 512))
      h.profile = Profile::Gable;
    b.id = key;
    b.parcel = city::derive(key, 1302);
    b.entrance = Point(r.world(h.entrance));
    b.base = r.frame.origin.z;
    b.height = h.height;
    b.foundation = .56;
    b.use = program == Office ? city::Use::Office : city::Use::Factory;
    b.floors = program == Office ? 2 : 1;
    b.roof = h.profile == Profile::Gable ? city::Roof::Gable : city::Roof::Flat;
    b.facade = h.palette.skin;
    auto x = r.frame.axes[0] * h.direction;
    b.orientation = std::atan2(x.y, x.x);
    for (Point offset :
         {Point(-.5, 0), Point(.5, 0), Point(.5, 1), Point(-.5, 1)})
      b.footprint.emplace_back(
          r.world(h.yard(offset * Point{h.width, h.depth})));
  }
  h.envelope = city::envelope(b, s.utilities);
  h.frame = {int(std::ceil(h.depth / (program == Stamping ? 4. : 5.))),
             program == Stamping ? .42 : .29, b.foundation, program == Office};
  h.services = {h.height - 1.2, program == Office ? 2u : 3u,
                program == Stamping || program == Assembly};
  auto &plan = h.plan;
  plan.building = b.id;
  plan.origin = V(b.footprint[0], b.base);
  plan.x = Point(r.frame.axes[0]) * h.direction;
  plan.y = Point(r.frame.axes[1]) * h.direction;
  plan.powered = site.plant.power.served >= site.plant.power.demand;
  plan.thickness = .2;
  for (unsigned i = 0; i < b.floors; i++) {
    double z = h.height * i / b.floors;
    city::home::Box space{
        {.2, .2, z},
        {h.width - .2, h.depth - .2, z + h.height / b.floors - .25}};
    auto id = city::derive(b.id, 1303, i);
    plan.levels.push_back({id, space, 0, 0});
    plan.rooms.push_back(
        {id, i, i ? city::home::Purpose::Office : city::home::Purpose::Hall,
         space});
    plan.surfaces.push_back({{0, 0, z - .21}, {h.width, h.depth, z}});
  }
  double m = h.width * .5;
  plan.doors.push_back({city::derive(key, 1304),
                        0,
                        plan.rooms[0].id,
                        {{m - 1., -.1, 0}, {m + 1., .1, 2.65}},
                        {m - 1., 0}});
  if (program == Office) {
    plan.stairs.push_back({plan.rooms[0].id,
                           plan.rooms[1].id,
                           {{m - 1, 9, 0}, {m + 1, 14, h.height * .5}},
                           13,
                           11});
    for (int i = 0; i < 2; i++)
      plan.rooms.push_back(
          {city::derive(key, 1305, i),
           0,
           i ? city::home::Purpose::Bath : city::home::Purpose::Kitchen,
           {{.28 + i * m, 8, 0}, {m - .28 + i * m, h.depth - .28, 3.3}}});
  }
  for (auto &u : h.units) {
    auto spec = industry::specification(u.type);
    Point c = u.at + Point(m, 0), half = Point(spec.size) * .5;
    plan.barriers.push_back({V(c - half, 0), V(c + half, spec.size.z)});
  }
  return h;
}
} // namespace
Point Hall::station() const {
  return program == Assembly           ? Point{0, 4.3}
         : program == Program::Welding ? operatorPoint
                                       : Point{0, 3.2};
}
const Hall &Campus::hall(Program p) const { return halls.at(unsigned(p)); }
bool Campus::paved(Point p) const {
  return within(p - Point(14.8, -4.72), {4.68, 2.24}) ||
         within(p - Point(105, -4.72), {4.4, 2.24}) ||
         within(p - Point(0, 26), {27, 29}) ||
         within(p - Point(75, 26), {36, 29}) ||
         within(p - Point(33, 26), {6.2, 1.6});
}
bool Campus::contains(Point p) const {
  return paved(p) || (std::abs(p.x) <= source.width / 2 &&
                      p.y >= -source.approach - .24 && p.y < 0);
}
double Campus::height(Point p) const {
  if (p.x > 27 && p.x < 39)
    return elevation *
           glm::smoothstep(0., 1., std::min(p.x - 27., 39. - p.x) / 1.85);
  if (p.y < 0 && std::abs(p.x) < source.width / 2)
    return source.floor(p);
  return 0;
}
bool Campus::clear(Point p, bool open) const {
  if (!contains(p))
    return false;
  if (p.y < -2.72 && p.y > -3.28 && p.x > 9.9 && p.x < 27 &&
      std::abs(p.x - 13.6) > 1.12)
    return false;
  if (p.y < -2.97 && std::abs(p.x) < source.width / 2)
    return source.clear(p, open);
  if (p.y < 0 && std::abs(p.x) < 10 && p.y > -1.4 &&
      (std::abs(std::abs(p.x) - 1.41) < .38 ||
       std::abs(std::abs(p.x - source.bayX) - 1.862) < .38))
    return false;
  if (p.y < 0 && std::abs(p.x) < 1.18 && p.y < -.34)
    return true;
  for (auto &b : fixed)
    if (within(p - b.center, b.half + .24))
      return false;
  for (auto &u : outdoor)
    if (within(p - u.at,
               Point(industry::specification(u.type).size) * .5 + .24))
      return false;
  for (auto &h : halls) {
    auto q = h.local(p);
    if (h.program != Program::Welding && q.y < 0 && q.y > -1.18) {
      double dock = h.program == Warehouse ? 7. : h.width * .256;
      if (std::abs(q.x - dock) < 2.52)
        return false;
    }
    if (std::abs(q.x) > h.width / 2 + .24 || q.y < -.24 || q.y > h.depth + .24)
      continue;
    if (h.program == Program::Welding) {
      if (!source.clear(q, open))
        return false;
    } else {
      if (q.y < .45) {
        if (std::abs(q.x) > .72)
          return false;
      } else if (std::abs(q.x) > h.width / 2 - .58 || q.y > h.depth - .55)
        return false;
      if (h.frame.core &&
          (within(q - Point{0, 11.5}, {1.28, 2.8}) ||
           (std::abs(std::abs(q.x) - 1.245) < .29 &&
            ((q.y > 1.82 && q.y < 6.17) || (q.y > 7.84 && q.y < 15.99)))))
        return false;
      if (!h.frame.core && q.y > h.depth - 1.055)
        return false;
      if (h.program == Assembly &&
          (within(q - Point{9.62, 5.37}, {.78, 1.229}) ||
           within(q - Point{8.55, 12.81}, {1.852, .72}) ||
           within(q - Point{-5.35, 15}, {.438, 2.662})))
        return false;
      if (h.program == Food &&
          within(q - Point{4.933, h.depth - 6.57}, {5.04, .49}))
        return false;
      if (within(q - Point{.29 - h.width * .5, 4.33}, {.47, 1.13}))
        return false;
    }
    for (auto &b : h.plan.barriers) {
      auto center = Point(b.center()) - Point(h.width / 2, 0);
      if (within(q - center, Point(b.size()) * .5 + .24))
        return false;
    }
  }
  return true;
}
std::vector<Point> Campus::path(Program program) const {
  std::vector<Point> path{{0, -source.approach}, {0, -2.33}};
  if (program != Program::Welding) {
    path.push_back({13.6, -2.33});
    path.push_back({13.6, 26});
    auto &h = hall(program);
    path.push_back({h.entrance.x, 26});
    path.push_back(h.entrance);
  }
  path.push_back(hall(program).yard(hall(program).station()));
  return path;
}
std::vector<Point> Campus::truckRoute() const {
  std::vector<Point> path;
  for (double y = -3; y < 14; y += .25)
    path.emplace_back(105, y);
  for (int i = 0; i <= 96; i++) {
    double a = i * std::numbers::pi / 96;
    path.emplace_back(99 + 6 * std::cos(a), 14 + 6 * std::sin(a));
  }
  // Reverse square to the warehouse dock.
  for (double y = 14.25; y <= 30.5; y += .25)
    path.emplace_back(93, y);
  return path;
}
Proposal generateCampus(const city::Snapshot &s, const Site &site, Id seed) {
  auto &plant = site.plant;
  auto &r = site.rooms[1];
  if (!plant.operational)
    return std::unexpected(Unbuilt::NotCommissioned);
  if (!plant.freight || plant.loading.size() != 4)
    return std::unexpected(Unbuilt::MissingFreight);
  if (r.width < 16 || r.width > 23 || r.depth < 19.9 || r.depth > 24)
    return std::unexpected(Unbuilt::Footprint);
  Campus c{plant.id,
           r,
           33,
           0,
           {},
           {{{17.9, 1.6}, {2.3, 2.15}},
            {{21, 12}, {3, 6}},
            {{12.14, -.37}, {.22, .22}},
            {{15.06, -.37}, {.22, .22}},
            {{17.733, 41}, {.08, 5.}},
            {{24.931, 41}, {.08, 5.}},
            {{21.33, 36}, {3.6, .08}}},
           {{Container, {105, 49}},
            {Cabinet, {-14, 20}},
            {StockBars, {65, 21}},
            {Refrigeration, {84, 21}},
            {Transformer, {21, 40}},
            {Cabinet, {21, 44}}},
           {}};
  auto original =
      std::ranges::find(s.buildings, r.building, &city::Building::id);
  if (original == s.buildings.end() || plant.building != r.building)
    throw std::logic_error("missing campus anchor");
  for (auto &recipe : recipes())
    c.halls.push_back(build(recipe, site, s, seed));
  for (auto &other : s.buildings)
    if (other.id != r.building)
      for (auto p : other.footprint)
        if (c.paved(r.local(p)))
          return std::unexpected(Unbuilt::Occupied);
  bool crossed = false;
  for (auto &e : s.graph.edges)
    for (size_t i = 1; i < e.line.size(); ++i) {
      Point a = r.local(e.line[i - 1]), b = r.local(e.line[i]);
      if (std::min(a.y, b.y) < 26 && std::max(a.y, b.y) > 26 &&
          std::abs(a.x - 33) < 1 && std::abs(a.x - b.x) < .1) {
        c.crossing = a.x;
        crossed = true;
      }
      int count = int(std::ceil(glm::distance(a, b)));
      for (int j = 0; j < count; j++) {
        auto q = glm::mix(a, b, double(j) / count);
        if (within(q - Point(0, 26), Point(27, 29) + e.width * .5) ||
            within(q - Point(75, 26), Point(36, 29) + e.width * .5))
          return std::unexpected(Unbuilt::Street);
      }
    }
  if (!crossed)
    return std::unexpected(Unbuilt::Street);
  auto ground = (*s.grid)(Point(r.world({c.crossing, 26})));
  c.elevation = ground.height + .235 - r.frame.origin.z;
  if (std::abs(c.elevation) > 1.5)
    return std::unexpected(Unbuilt::Slope);
  for (auto &h : c.halls) {
    if (h.entrance.y > 30) {
      for (double x = -h.width * .41; x < h.width * .41;
           x += h.palette.plantSpacing)
        c.greenBuffer.emplace_back(h.entrance.x + x, 55.94);
    }
    for (size_t i = 0; i < h.units.size(); ++i) {
      auto &u = h.units[i];
      auto spec = industry::specification(u.type);
      for (size_t j = 0; j < i; ++j) {
        auto &v = h.units[j];
        auto other = industry::specification(v.type);
        if (within(u.at - v.at, Point(spec.size + other.size) * .5 +
                                    std::max(spec.service, other.service)))
          return std::unexpected(Unbuilt::Clearance);
      }
    }
  }
  return c;
}
} // namespace omg::architecture
