#include "engine/settlement/city_style.hpp"
#include "engine/settlement/global.hpp"
#include "game/runtime/city_maps.hpp"
#include "game/runtime/nature_maps.hpp"
#include "game/runtime/planet_city.hpp"
#include <cstring>
#include <gtest/gtest.h>
#include <iostream>
#include <set>

namespace {
using namespace omg;
using namespace city::home;
using city::Id;
using city::Point;
namespace walkable = settlement::walkable;

TEST(PlanetInteriorGen, ScanTupleAndRepeatGutters) {
  const auto &a = env::interiorAtlas();
  a.validate();
  ASSERT_EQ(a.model, Material::Model::Interior);
  EXPECT_TRUE(a.albedoMap->srgb);
  EXPECT_FALSE(a.normalMap->srgb || a.ormMap->srgb);
  ASSERT_EQ(a.albedoMap->width, 1584u);
  ASSERT_EQ(a.albedoMap->height, 1584u);
  auto bad = a;
  bad.normalMap.reset();
  EXPECT_THROW(bad.validate(), std::invalid_argument);
  unsigned slot{};
  for (auto name : {"interior_parquet", "interior_oak", "interior_walnut",
                    "interior_plaster", "interior_linen", "interior_rug",
                    "interior_leather", "interior_stone", "interior_tile"}) {
    SCOPED_TRACE(name);
    const auto source = env::planetMaterial(name, 512);
    for (unsigned y = 0; y < 528; ++y)
      for (unsigned x = 0; x < 528; ++x) {
        const unsigned i =
            4 * ((slot / 3 * 528 + y) * 1584 + slot % 3 * 528 + x);
        const unsigned j = 4 * (((y + 504) % 512) * 512 + (x + 504) % 512);
        for (auto map :
             {&Material::albedoMap, &Material::normalMap, &Material::ormMap})
          if (std::memcmp((a.*map)->rgba.data() + i,
                          (source.*map)->rgba.data() + j, 4))
            FAIL() << "chart/gutter mismatch at " << x << "," << y;
        auto &n = a.normalMap->rgba;
        if (a.ormMap->rgba[i + 2] || n[i + 2] < 128 ||
            std::abs(glm::length(glm::vec3(n[i], n[i + 1], n[i + 2]) / 127.5f -
                                 1.f) -
                     1.f) > .007f)
          FAIL() << "invalid dielectric normal/metal at " << x << "," << y;
      }
    ++slot;
  }
}

// Independent of the installer's coordinate decomposition. Traverse only
// segments that the production continuous walker can actually complete.
bool reachable(const Collision &c, const Room &room, Vec start, Vec goal) {
  if (!canStand(c, start) || !canStand(c, goal))
    return false;
  constexpr double step = .125;
  int nx = int(room.clear.size().x / step) + 2,
      ny = int(room.clear.size().y / step) + 2;
  std::vector<bool> seen(nx * ny);
  std::vector<Vec> queue{start};
  for (size_t i = 0; i < queue.size(); ++i) {
    const auto p = queue[i];
    if (glm::distance(walk(c, p, Point(goal - p)), goal) < 1.e-5)
      return true;
    for (auto offset :
         {Point{0, step}, Point{0, -step}, Point{step, 0}, Point{-step, 0}}) {
      auto next = p + Vec(offset, 0);
      auto xy = Point(next - room.clear.lo);
      if (glm::any(glm::lessThan(xy, Point(0))) ||
          glm::any(glm::greaterThan(xy, Point(room.clear.size()))))
        continue;
      auto index =
          int(std::round(xy.y / step)) * nx + int(std::round(xy.x / step));
      if (seen[index])
        continue;
      if (glm::distance(walk(c, p, offset), next) > 1.e-5)
        continue;
      seen[index] = true;
      queue.push_back(next);
    }
  }
  return false;
}

constexpr double eps = 2.e-5;
bool intersects(Box a, Box b) {
  return glm::all(
      glm::greaterThan(glm::min(a.hi, b.hi) - glm::max(a.lo, b.lo), Vec(eps)));
}

Box bounds(const Mesh &m, unsigned start, unsigned end) {
  Box b{m.vertices.at(start).position, m.vertices.at(start).position};
  for (unsigned i = start; i < end; ++i) {
    Vec p = m.vertices.at(i).position;
    b.lo = glm::min(b.lo, p);
    b.hi = glm::max(b.hi, p);
  }
  return b;
}

void checkRoom(const Plan &p, const Room &r, const Fitout &f) {
  ASSERT_TRUE(f.core);
  ASSERT_FALSE(f.pieces.empty());
  std::vector<double> open(p.doors.size(), 1.);
  Collision c{p, f.obstacles, open, {}};
  ASSERT_TRUE(canStand(c, *f.core));
  auto check = f.obstacles;
  unsigned next{};
  for (auto &item : f.pieces) {
    ASSERT_EQ(next, item.firstVertex);
    ASSERT_LT(next, item.endVertex);
    next = item.endVertex;
    const auto box = bounds(f.mesh, item.firstVertex, item.endVertex);
    check.push_back(box);
    EXPECT_TRUE(glm::all(glm::greaterThanEqual(box.lo, item.bounds.lo - eps)));
    EXPECT_TRUE(glm::all(glm::lessThanEqual(box.hi, item.bounds.hi + eps)));
    if (item.mount == Mount::Floor)
      EXPECT_NEAR(box.lo.z, r.clear.lo.z, eps);
    if (item.mount == Mount::Wall)
      EXPECT_LT(std::min({box.lo.x - r.clear.lo.x, box.lo.y - r.clear.lo.y,
                          r.clear.hi.x - box.hi.x, r.clear.hi.y - box.hi.y}),
                .008);
    if (item.mount == Mount::Mat)
      EXPECT_NEAR(box.lo.z, r.clear.lo.z, .01);
    for (const auto &other : f.pieces)
      if (item.firstVertex < other.firstVertex && item.mount != Mount::Mat &&
          other.mount != Mount::Mat)
        EXPECT_FALSE(intersects(
            box, bounds(f.mesh, other.firstVertex, other.endVertex)));
  }
  EXPECT_EQ(next, f.mesh.vertices.size());
  for (auto &detail : f.details) {
    const auto b = bounds(f.mesh, detail.firstVertex, detail.endVertex);
    EXPECT_NEAR(b.lo.z, detail.supportZ, eps);
    // A real horizontal support face must be present underneath the props.
    bool supported = false;
    for (size_t i = 0; i < f.mesh.indices.size(); i += 3) {
      auto k = f.mesh.indices[i];
      if (k >= detail.firstVertex)
        continue;
      const auto &v = f.mesh.vertices[k];
      if (v.normal.z < .999 || std::abs(v.position.z - detail.supportZ) > eps)
        continue;
      Box top{v.position, v.position};
      for (unsigned j : {1u, 2u}) {
        Vec q = f.mesh.vertices[f.mesh.indices[i + j]].position;
        top.lo = glm::min(top.lo, q);
        top.hi = glm::max(top.hi, q);
      }
      if (top.hi.z - top.lo.z < eps &&
          glm::all(glm::lessThan(Point(top.lo), Point(b.hi))) &&
          glm::all(glm::greaterThan(Point(top.hi), Point(b.lo)))) {
        supported = true;
        break;
      }
    }
    EXPECT_TRUE(supported) << detail.supportZ;
  }
  for (auto &a : f.obstacles)
    for (auto &b : f.obstacles)
      if (&a != &b)
        EXPECT_FALSE(intersects(a, b));
  for (auto &b : check) {
    ASSERT_TRUE(glm::all(glm::greaterThanEqual(b.lo, r.clear.lo - eps)));
    ASSERT_TRUE(glm::all(glm::lessThanEqual(b.hi, r.clear.hi + eps)));
    for (auto &s : p.stairs)
      if (s.lower == r.id || s.upper == r.id) {
        auto well = s.well;
        well.hi.z += bodyHeight;
        EXPECT_FALSE(intersects(b, well));
      }
    for (auto &w : p.windows)
      if (w.room == r.id) {
        auto pane = w.opening;
        unsigned v = 1 - w.wall % 2;
        pane.hi[v] += .69;
        pane.lo[v] -= .69;
        pane.lo.z -= .04;
        pane.hi.z = r.clear.hi.z;
        EXPECT_FALSE(intersects(b, pane));
      }
  }
  for (auto &d : p.doors)
    if (d.from == r.id || d.to == r.id) {
      auto q = d.passage().center();
      q.z = r.clear.lo.z;
      auto u = d.from ? 0 : 1;
      q[u] = q[u] < r.clear.center()[u] ? r.clear.lo[u] + .32
                                        : r.clear.hi[u] - .32;
      ASSERT_TRUE(reachable(c, r, q, *f.core)) << "from " << q.x << "," << q.y;
      for (auto &body : d.bodies())
        for (int i = 0; i <= 180; ++i) {
          Box sweep{Vec(d.rotate(Point(body.lo), i / 180.), body.lo.z),
                    Vec(d.rotate(Point(body.lo), i / 180.), body.hi.z)};
          for (double x : {body.lo.x, body.hi.x})
            for (double y : {body.lo.y, body.hi.y}) {
              Vec v{d.rotate({x, y}, i / 180.), body.lo.z};
              sweep.lo = glm::min(sweep.lo, v);
              sweep.hi = glm::max(sweep.hi, v);
            }
          for (auto &b : check)
            ASSERT_FALSE(intersects(sweep, b));
        }
    }
}

TEST(PlanetInteriorGen, GradedDistrictClearanceDiversityAndReplay) {
  auto world = city::planSettlements({});
  auto place =
      std::ranges::max_element(world.places, {}, &city::Place::residents);
  city::Request request{};
  request.config = world.local(place->id);
  request.deferPavement = true;
  request.planetFacades = true;
  auto lease = std::make_shared<city::Snapshot>(city::generate(request));
  const auto seed = world.config.world.seed;
  auto site = walkable::trySelectPlayableSite(*lease, seed).value();
  std::vector<walkable::StreetProp> street;
  walkable::PlanetCity district(site, lease, place->id, seed, street,
                                [](walkable::Point) { return true; });
  std::array<std::set<unsigned>, 8> variants;
  std::set<unsigned> themes, walls;
  std::array<std::set<std::vector<unsigned>>, 8> silhouettes;
  size_t showerScreens{};
  size_t rooms{}, pieces{}, details{}, compact{}, clearHalls{}, doors{},
      windows{};
  std::array<unsigned, 4> addresses{};
  for (auto &[id, lot] : district.homes().lots()) {
    auto use = lot.building->use;
    if (use != city::Use::Shop && use != city::Use::House &&
        use != city::Use::Apartment && use != city::Use::Office)
      continue;
    auto &count = addresses[unsigned(use)];
    auto &p = district.floorPlan(id);
    if (p.levels.empty())
      continue;
    ASSERT_TRUE(p.planetary);
    ++count;
    auto replay = p;
    std::ranges::reverse(replay.windows);
    std::ranges::reverse(replay.doors);
    std::ranges::reverse(replay.rooms);
    std::map<Id, Fitout> original;
    for (auto &r : p.rooms)
      original.emplace(r.id, furnish(p, r));
    for (auto &r : replay.rooms) {
      SCOPED_TRACE(testing::Message()
                   << id << " room=" << r.id << " purpose=" << int(r.purpose));
      auto &f = original.at(r.id);
      auto second = furnish(replay, r);
      ASSERT_EQ(f.obstacles, second.obstacles);
      ASSERT_EQ(f.mesh.indices, second.mesh.indices);
      ASSERT_EQ(f.mesh.vertices.size(), second.mesh.vertices.size());
      if (f.mesh.vertices.empty()) {
        ASSERT_EQ(r.purpose, Purpose::Hall);
        ++clearHalls;
        continue;
      }
      ASSERT_EQ(0,
                std::memcmp(f.mesh.vertices.data(), second.mesh.vertices.data(),
                            f.mesh.vertices.size() * sizeof(Vertex)));
      ASSERT_NO_FATAL_FAILURE(checkRoom(p, r, f));
      std::vector<unsigned> signature;
      for (auto &item : f.pieces)
        signature.push_back(item.endVertex - item.firstVertex);
      std::ranges::sort(signature);
      if (f.layout < 4)
        silhouettes[unsigned(r.purpose)].insert(signature);
      for (auto &part : f.mesh.subsets) {
        if (part.materialSlot == 1) {
          EXPECT_EQ(r.purpose, Purpose::Bath);
          ++showerScreens;
        }
        for (unsigned i = part.first; i < part.first + part.count; ++i)
          if ((part.materialSlot == 1) !=
              (f.mesh.vertices[f.mesh.indices[i]].metalRough.x ==
               finish(Finish::ReededGlass, 0).x))
            FAIL() << "glass not isolated in pane subset";
      }
      ++rooms;
      pieces += f.pieces.size();
      details += f.details.size();
      for (auto &d : p.doors)
        doors += d.to == r.id || d.from == r.id;
      for (auto &w : p.windows)
        windows += w.room == r.id;
      themes.insert(f.theme);
      walls.insert(f.wall);
      if (f.layout >= 4)
        ++compact;
      else
        variants[unsigned(r.purpose)].insert(f.layout);
      if (r.purpose == Purpose::Shop)
        EXPECT_EQ(p.storefront,
                  city::cityStyle(place->id, id, city::Program::shop).rhythm);
    }
  }
  std::cout << "rooms=" << rooms << " pieces=" << pieces
            << " supported groups=" << details << " compact=" << compact
            << " clear halls=" << clearHalls << " doors=" << doors
            << " windows=" << windows << " addresses";
  for (auto n : addresses) {
    std::cout << " " << n;
    EXPECT_GT(n, 0u);
  }
  std::cout << " layouts";
  constexpr unsigned minimum[]{2, 3, 3, 3, 2, 2, 4, 2};
  for (unsigned i = 0; i < 8; ++i) {
    std::cout << " " << variants[i].size();
    EXPECT_GE(variants[i].size(), minimum[i]) << i;
    if (i != unsigned(Purpose::Hall))
      EXPECT_GE(silhouettes[i].size(), minimum[i]) << i;
  }
  std::cout << " screens=" << showerScreens << std::endl;
  EXPECT_EQ(themes.size(), 4u);
  EXPECT_EQ(walls.size(), 4u);
  EXPECT_GT(showerScreens, 0u);
  EXPECT_GE(rooms, 40u);
  EXPECT_GT(details, 40u);
}
} // namespace
