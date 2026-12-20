#include "engine/settlement/city_style.hpp"
#include "tests/planet_stair_audit.hpp"
#include "engine/settlement/global.hpp"
#include "engine/renderer/reference_mesh.hpp"
#include "engine/rhi/scene_data.hpp"
#include "game/hillside/style.hpp"
#include "game/runtime/city_maps.hpp"
#include "game/runtime/nature_maps.hpp"
#include "game/runtime/planet_city.hpp"
#include "game/runtime/home_garden.hpp"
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

TEST(PlanetInteriorGen, CoreFurnitureUsesSharedScans) {
  hillside::Prop sofa{};
  sofa.asset = "sofa";
  sofa.box.half = {1.09, .45, .42};
  auto model = std::make_shared<Mesh>(
      hillside::propMesh(hillside::StylePack::UrbanModern, sofa));
  auto has = [&](Finish tag) {
    return std::ranges::any_of(model->vertices, [&](const Vertex &v) {
      return v.metalRough.x == finish(tag, 0).x;
    });
  };
  ASSERT_TRUE(has(Finish::Linen));
  ASSERT_TRUE(has(Finish::Walnut));
  auto shell = std::make_shared<Mesh>(cubeMesh());
  for (auto &v : shell->vertices)
    v.uv.x += 10000.f;
  Draw prop{model, 0, unsigned(model->indices.size()), true, true, glm::mat4(1), {}};
  prop.material.model = Material::Model::Interior;
  prop.material.baseColor = {.8f, .7f, .5f};
  prop.instances = std::make_shared<std::vector<glm::mat4>>(2, glm::mat4(1));
  std::array group{prop, prop, prop, prop};
  group[1].mesh = shell;
  group[1].count = unsigned(shell->indices.size());
  group[2].material.model = Material::Model::Glass;
  group[3].instances.reset();
  walkable::bindPlanetFurniture(group);
  const auto &m = group[0].material;
  const auto &atlas = env::interiorAtlas();
  m.validate();
  EXPECT_EQ(m.albedoMap, atlas.albedoMap);
  EXPECT_EQ(m.normalMap, atlas.normalMap);
  EXPECT_EQ(m.ormMap, atlas.ormMap);
  EXPECT_EQ(m.normalScale, atlas.normalScale);
  EXPECT_EQ(m.baseColor, prop.material.baseColor);
  EXPECT_LT(scene_detail::objectData(group[0]).factors.z, 0.f);
  for (size_t i = 1; i < group.size(); ++i)
    EXPECT_FALSE(group[i].material.textured());
}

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

void checkRoom(const Plan &p, const Room &r, const Fitout &f,
               std::span<const Box> furniture) {
  ASSERT_TRUE(f.core);
  ASSERT_FALSE(f.pieces.empty());
  std::vector<double> open(p.doors.size(), 1.);
  Collision c{p, furniture, open, {}};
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
    for (auto &s : p.stairs) {
      auto well = s.well;
      well.hi.z += bodyHeight;
      EXPECT_FALSE(intersects(b, well));
    }
    if (const auto &court = p.levels.at(r.floor).court)
      EXPECT_FALSE(intersects(b, *court));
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

struct Coverage {
  size_t total{}, entered{};
  double glass{}, wall{};

  void inspect(const city::Building &b, const city::Envelope &e,
               const Plan &p) {
    ++total;
    ASSERT_FALSE(p.levels.empty());
    ASSERT_EQ(p.use, b.use);
    ASSERT_EQ(p.levels.size(), b.floors);
    ASSERT_EQ(p.stairs.size() + 1, b.floors);
    ASSERT_FALSE(p.rooms.empty());
    ASSERT_FALSE(p.doors.empty());
    ASSERT_EQ(p.doors.front().from, 0u);
    ASSERT_EQ(p.windows.size(), e.windows.size());
    ASSERT_TRUE(b.walls);
    for (auto &w : e.windows) {
      auto role = b.walls->at(w.wall);
      const auto sill = w.corners[0].z - e.floors.at(w.floor).base;
      if (sill < .6) {
        EXPECT_EQ(w.floor, 0u);
        EXPECT_TRUE(role == city::WallRole::Frontage ||
                    role == city::WallRole::StreetSide);
        EXPECT_TRUE(b.use == city::Use::Shop || b.use == city::Use::Office);
      }
      glass += glm::distance(w.corners[0], w.corners[1]) *
               glm::distance(w.corners[1], w.corners[2]);
    }
    for (unsigned k = 0; k < b.floors; ++k) {
      auto &f = e.floors.at(k);
      for (unsigned i = 0; i < 4; ++i)
        wall += (f.ceiling + .20 - f.base) *
                glm::distance(f.boundary.at(i), f.boundary.at((i + 1) % 4));
      EXPECT_TRUE(std::ranges::any_of(p.rooms, [&](auto &r) {
        return r.floor == k && r.purpose != Purpose::Hall;
      }));
      const auto &level = p.levels[k];
      ASSERT_EQ(level.court.has_value(), !f.courtyard.empty());
      if (level.court) {
        auto cut = *level.court;
        for (auto q : f.courtyard) {
          auto v = p.local(Vec(q, f.base));
          EXPECT_NEAR(std::abs(v.x - cut.center().x), cut.size().x * .5, eps);
          EXPECT_NEAR(std::abs(v.y - cut.center().y), cut.size().y * .5, eps);
        }
        cut.lo.z = level.inside.lo.z - .20;
        cut.hi.z = level.inside.hi.z;
        for (auto &surface : p.surfaces)
          EXPECT_FALSE(intersects(cut, surface));
        for (auto &stair : p.stairs)
          EXPECT_FALSE(intersects(cut, stair.well));
      }
    }
    auto climate = initial(p, {});
    ASSERT_EQ(climate.air.size(), p.rooms.size());
    for (size_t i = 0; i < p.windows.size(); ++i)
      climate.windows[i] = p.windows[i].operable;
    ventilate(p, climate, {}, 1., p.doors.front().to);
    for (auto &room : climate.air) {
      EXPECT_GT(room.volume, 0.);
      EXPECT_TRUE(std::isfinite(room.kelvin));
    }
    ++entered;
  }
};

void audit(const walkable::XiangzhouSite &site, const city::Lease &lease,
           city::Id place, std::uint64_t seed, bool primary) {
  SCOPED_TRACE(place);
  std::vector<walkable::StreetProp> street;
  walkable::PlanetCity district(site, lease, place, seed, street,
                                [](walkable::Point) { return true; });
  const auto &survey = district.weatherSurvey();
  const auto replaced = lease->buildings.size() - survey.buildings.size();
  if (primary) {
    EXPECT_EQ(survey.buildings.size(), 203u);
    EXPECT_EQ(replaced, 4u);
  }
  std::set<Id> core;
  for (auto &lot : site.district.parcels) {
    ASSERT_TRUE(core.insert(lot.id).second);
    ASSERT_GT(lot.floors, 0);
    EXPECT_GT(glm::distance(Point(lot.origin.x, lot.origin.y),
                            Point(lot.approach.x, lot.approach.y)),
              bodyRadius);
  }
  EXPECT_EQ(core.size(), 7u);
  ASSERT_EQ(district.homes().lots().size(), survey.buildings.size());
  constexpr size_t programs = unsigned(Purpose::Reading) + 1;
  std::array<std::set<unsigned>, programs> variants;
  std::set<unsigned> themes, walls;
  std::array<std::set<std::vector<unsigned>>, programs> silhouettes;
  size_t showerScreens{};
  size_t rooms{}, pieces{}, details{}, compact{}, clearHalls{}, doors{},
      windows{};
  std::array<Coverage, 6> coverage{};
  size_t courts{}, shafts{}, flights{};
  for (auto &b : survey.buildings) {
    const auto id = b.id;
    SCOPED_TRACE(id);
    ASSERT_TRUE(district.homes().lots().contains(id));
    auto &p = district.floorPlan(id);
    ASSERT_TRUE(p.planetary);
    auto env = city::envelope(b, survey.utilities);
    ASSERT_NO_FATAL_FAILURE(coverage[unsigned(b.use)].inspect(b, env, p));
    courts += p.levels.front().court.has_value();
    const auto &lot=*std::ranges::find(survey.parcels,b.parcel,&city::Parcel::id);
    auto frontage=garden(p,b,lot,*survey.grid,296.15,survey.site.wetness);
    for (const auto &step:p.surfaces) {
      if (step.hi.y>0.) continue;
      for (const auto &box:frontage.obstacles)
        ASSERT_FALSE(intersects(box,step)) << "frontage intersects entry stair";
    }
    auto replay = p;
    std::ranges::reverse(replay.windows);
    std::ranges::reverse(replay.doors);
    std::ranges::reverse(replay.rooms);
    std::map<Id, Fitout> original;
    std::vector<Box> furniture;
    for (auto &r : p.rooms) {
      auto &f = original.emplace(r.id, furnish(p, r)).first->second;
      furniture.insert(furniture.end(), f.obstacles.begin(), f.obstacles.end());
    }
    flights+=p.stairs.size();
    ASSERT_NO_FATAL_FAILURE(omg::city::home::audit::climb(p, furniture));
    if (p.lift) {
      ++shafts;
      for(auto &box:furniture) ASSERT_FALSE(intersects(*p.lift,box));
      for(auto &box:p.surfaces) ASSERT_FALSE(intersects(*p.lift,box));
    }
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
      ASSERT_NO_FATAL_FAILURE(checkRoom(p, r, f, furniture));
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
                  city::cityStyle(place, id, city::Program::shop).rhythm);
    }
  }
  std::cout << "rooms=" << rooms << " pieces=" << pieces
            << " supported groups=" << details << " compact=" << compact
            << " clear halls=" << clearHalls << " doors=" << doors
            << " windows=" << windows << " addresses";
  constexpr const char *names[]{"House",  "Apartment", "Shop",
                                "Office", "Factory",   "Civic"};
  size_t entered{};
  double glass{}, wall{};
  for (unsigned i = 0; i < coverage.size(); ++i) {
    auto &row = coverage[i];
    std::cout << " " << names[i] << "=" << row.entered << "/" << row.total;
    if (primary)
      EXPECT_GT(row.total, 0u);
    EXPECT_EQ(row.entered, row.total);
    entered += row.entered;
    glass += row.glass;
    wall += row.wall;
  }
  ASSERT_EQ(entered, survey.buildings.size());
  ASSERT_GT(wall, 0.);
  EXPECT_LT(glass / wall, .30);
  std::cout << " place=" << place << " entered=" << entered
            << " coreLots=" << core.size() << " replaced=" << replaced
            << " flights=" << flights << " shafts=" << shafts << " courts=" << courts << " WWR=" << 100. * glass / wall;
  if (!primary) {
    std::cout << std::endl;
    return;
  }
  std::cout << " layouts";
  constexpr unsigned minimum[]{2, 3, 3, 3, 2, 2, 4, 2, 2, 1, 1, 1};
  static_assert(std::size(minimum) == programs);
  for (unsigned i = 0; i < programs; ++i) {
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

constexpr Id primaryCity = 14891676709917541022ull;
void auditCity(const city::GlobalPlan &world, Id place) {
  city::Request request{};
  request.config = world.local(place);
  request.deferPavement = true;
  request.planetFacades = true;
  auto lease = std::make_shared<city::Snapshot>(city::generate(request));
  const auto seed = world.config.world.seed;
  auto site = walkable::trySelectPlayableSite(*lease, seed);
  ASSERT_TRUE(site) << place;
  audit(*site, lease, place, seed, place == primaryCity);
}

TEST(PlanetInteriorGen, GradedDistrictClearanceDiversityAndReplay) {
  auditCity(city::planSettlements({}), primaryCity);
}
TEST(PlanetAllInteriors, TwoAdditionalPlanetRegions) {
  auto world = city::planSettlements({});
  for (Id place : {3007371326487892650ull, 13015176010658341220ull})
    auditCity(world, place);
}
} // namespace
