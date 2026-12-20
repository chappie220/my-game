#include "engine/settlement/global.hpp"
#include "game/runtime/planet_city.hpp"
#include <gtest/gtest.h>
#include <iostream>
#include <set>

namespace {
using namespace omg::city;
using namespace omg::city::home;
namespace walkable = omg::settlement::walkable;

struct Totals {
  size_t buildings{}, windows{}, rooms{}, panes{}, three{}, dark{}, operable{},
      lowSide{};
  double wallArea{}, glass{}, width{}, front{};
  void add(const Building &b, const Envelope &e, const Plan &p) {
    ++buildings;
    for (auto &floor : e.floors) {
      for (unsigned i = 0; i < 4; ++i) {
        auto length =
            glm::distance(floor.boundary[i], floor.boundary[(i + 1) % 4]);
        wallArea += length * (floor.ceiling + .20 - floor.base);
        if (!i)
          front += length;
      }
    }
    windows += e.windows.size();
    for (auto &w : e.windows) {
      auto span = glm::distance(w.corners[0], w.corners[1]);
      glass += span * glm::distance(w.corners[1], w.corners[2]);
      if (!w.wall)
        width += span;
      if (!w.floor && w.wall && w.corners.front().z - b.base < .6)
        ++lowSide;
    }
    for (auto &r : p.rooms) {
      if (furnish(p, r).mesh.vertices.empty())
        continue;
      unsigned count = 0;
      bool vents = false;
      for (auto &w : p.windows)
        if (w.room == r.id) {
          ++count;
          vents |= w.operable;
        }
      ++rooms;
      panes += count;
      three += count >= 3;
      dark += !count && r.purpose != Purpose::Hall;
      operable += vents;
    }
  }
  void report(const char *name) const {
    std::cout << name << " buildings=" << buildings << " area=" << wallArea
              << " glass=" << glass << " WWR=" << 100 * glass / wallArea
              << " width=" << width / front << " count=" << windows
              << " perBuilding=" << double(windows) / buildings
              << " fitted=" << rooms << " panes=" << panes;
    if (rooms)
      std::cout << " perRoom=" << double(panes) / rooms << " three=" << three
                << " pct=" << 100. * three / rooms << " dark=" << dark
                << " operable=" << operable;
    std::cout << " sideLow=" << lowSide << "\n";
  }
};

// Compare rectangles rather than just their count. The reduced proxy is
// flush with the wall, the fitted pane sits midway into its reveal.
void checkGeometry(const omg::Mesh &m, const Envelope &e, bool proxy) {
  std::vector<glm::dvec3> panes;
  std::vector<unsigned> tags;
  for (const auto &v : m.vertices)
    if (v.metalRough.y < 0) {
      panes.push_back(v.position);
      tags.push_back(unsigned(-v.metalRough.y - 1.f));
    }
  ASSERT_EQ(panes.size(), e.windows.size() * 4);
  std::vector<bool> matched(e.windows.size());
  for (size_t i = 0; i < panes.size(); i += 4) {
    auto found = std::ranges::find_if(e.windows, [&](const Opening &w) {
      auto offset = w.outward * (proxy ? e.wallThickness * .5 : 0.);
      for (unsigned j = 0; j < 4; ++j)
        if (glm::distance(w.corners[j] + offset, panes[i + j]) > .0002)
          return false;
      return true;
    });
    ASSERT_NE(found, e.windows.end());
    if (tags[i] & 32u) {
      EXPECT_EQ(found->floor, 0u);
      EXPECT_LT(found->corners.front().z - e.floors[0].base, .60);
    }
    auto index = found - e.windows.begin();
    EXPECT_FALSE(matched[index]);
    matched[index] = true;
  }
}

void checkHome(const Plan &p, const Envelope &e) {
  ASSERT_EQ(p.windows.size(), e.windows.size());
  std::set<Id> lit;
  for (const auto &win : p.windows) {
    auto it = std::ranges::find_if(e.windows, [&](const Opening &w) {
      return derive(w.id, 973, win.room) == win.id;
    });
    ASSERT_NE(it, e.windows.end());
    auto &w = *it;
    ASSERT_EQ(win.wall, w.wall);
    EXPECT_EQ(win.operable, w.operable);
    auto room = std::ranges::find(p.rooms, win.room, &Room::id);
    ASSERT_NE(room, p.rooms.end());
    ASSERT_EQ(w.floor, room->floor);
    auto a = p.local(w.corners[0]), b = p.local(w.corners[2]);
    const auto &box = win.opening;
    EXPECT_LT(glm::distance((a + b) * .5, box.center()), 1.e-6);
    for (unsigned axis : {w.wall % 2, 2u}) {
      EXPECT_NEAR(std::min(a[axis], b[axis]), box.lo[axis], 1.e-6);
      EXPECT_NEAR(std::max(a[axis], b[axis]), box.hi[axis], 1.e-6);
    }
    if (win.operable)
      lit.insert(win.room);
  }
  for (auto &r : p.rooms)
    if (r.purpose != Purpose::Hall)
      EXPECT_TRUE(lit.contains(r.id)) << r.id;
}

// Independent narrow-alley witness: project other footprint vertices onto
// the interior of this wall and check the signed distance from its plane.
bool alley(const Building &b, unsigned side,
           std::span<const Building> buildings) {
  Point a = b.footprint[side], along = b.footprint[(side + 1) % 4] - a;
  double length = glm::length(along);
  along /= length;
  for (auto &other : buildings)
    if (b.id != other.id)
      for (auto q : other.footprint) {
        double x = glm::dot(q - a, along),
               gap = glm::dot(q - a, Point(along.y, -along.x));
        if (x > .01 && x < length - .01 && gap > 0 && gap < 5.)
          return true;
      }
  return false;
}

TEST(PlanetGlazing, CrossStreetExposure) {
  // Exercise the classifier in isolation on an actual commercial footprint.
  // Keep the edge geometry fixed while varying public access and setback.
  auto world = planSettlements({});
  auto place = std::ranges::max_element(world.places, {}, &Place::residents);
  Request request{};
  request.config = world.local(place->id);
  request.deferPavement = true;
  auto survey = generate(request);
  auto shop = *std::ranges::find(survey.buildings, Use::Shop, &Building::use);
  auto a = shop.footprint[1], b = shop.footprint[2];
  auto along = glm::normalize(b - a);
  Point offset = Point(along.y, -along.x) * 7.;
  Graph roads;
  auto lot = *std::ranges::find(survey.parcels, shop.parcel, &Parcel::id);
  roads.edges.push_back(survey.graph.edges[lot.edge]);
  lot.edge = 0;
  roads.edges.push_back(
      {2, 0, 1, Road::Local, 10., .1, {a + offset, b + offset}});
  auto classify = [&] {
    classifyFacades({&shop, 1}, roads, {&lot, 1});
    auto env = envelope(shop, survey.utilities);
    return std::ranges::any_of(env.windows, [&](auto &w) {
      return w.wall == 1 && w.corners[0].z - shop.base < .6;
    });
  };
  EXPECT_TRUE(classify());
  EXPECT_EQ((*shop.walls)[1], WallRole::StreetSide);
  roads.edges.back().road = Road::Service;
  EXPECT_FALSE(classify());
  roads.edges.back().road = Road::Local;
  for (auto &q : roads.edges.back().line)
    q += 3. * offset;
  EXPECT_FALSE(classify());
}

TEST(PlanetGlazing, Survey) {
  auto world = planSettlements({});
  auto place = std::ranges::max_element(world.places, {}, &Place::residents);
  Request request{};
  request.config = world.local(place->id);
  request.deferPavement = true;
  request.planetFacades = true;
  auto lease = std::make_shared<Snapshot>(generate(request));
  const auto seed = world.config.world.seed;
  auto site = walkable::trySelectPlayableSite(*lease, seed).value();
  std::vector<walkable::StreetProp> street;
  walkable::PlanetCity district(site, lease, place->id, seed, street,
                                [](walkable::Point) { return true; });
  const auto &survey = district.weatherSurvey();
  auto reversed = lease->buildings;
  std::ranges::reverse(reversed);
  classifyFacades(reversed, lease->graph, lease->parcels);
  size_t blank{}, sparse{}, neighbors{}, corners{}, entered{},
      displayViolations{};
  Totals total;
  std::array<Totals, 6> uses{};
  for (auto &b : survey.buildings) {
    SCOPED_TRACE(b.id);
    auto env = envelope(b, survey.utilities);
    auto &p = district.floorPlan(b.id);
    ASSERT_TRUE(b.walls);
    auto same = std::ranges::find(reversed, b.id, &Building::id);
    ASSERT_NE(same, reversed.end());
    ASSERT_EQ(same->walls, b.walls);
    const auto &walls = *b.walls;
    EXPECT_EQ(walls[0], WallRole::Frontage);
    EXPECT_EQ(walls[2], WallRole::Rear);
    for (unsigned side : {1u, 3u}) {
      const bool empty = std::ranges::none_of(
          env.windows, [&](auto &w) { return w.wall == side; });
      if (alley(b, side, lease->buildings)) {
        ++neighbors;
        EXPECT_EQ(walls[side], WallRole::Gable);
      }
      if (walls[side] == WallRole::Gable) {
        ++blank;
        EXPECT_TRUE(empty);
      }
      if (walls[side] == WallRole::StreetSide)
        ++corners;
      if (walls[side] == WallRole::Secondary && !empty) {
        ++sparse;
        for (unsigned k = 0; k < b.floors; ++k)
          EXPECT_LE(std::ranges::count_if(env.windows,
                                          [&](auto &w) {
                                            return w.wall == side &&
                                                   w.floor == k;
                                          }),
                    2);
      }
    }
    for (auto &w : env.windows) {
      EXPECT_NE(w.id, env.entrance.id);
      auto role = walls[w.wall];
      auto sill = w.corners[0].z - env.floors[w.floor].base;
      if (sill < .60 &&
          (w.floor ||
           (role != WallRole::Frontage && role != WallRole::StreetSide) ||
           (b.use != Use::Shop && b.use != Use::Office)))
        ++displayViolations;
      if (role == WallRole::Secondary)
        EXPECT_GT(sill, 1.2);
    }
    if (!p.levels.empty()) {
      ++entered;
      ASSERT_NO_FATAL_FAILURE(checkHome(p, env));
    }
    ASSERT_NO_FATAL_FAILURE(
        checkGeometry(buildingMesh(b, true, place->id), env, false));
    ASSERT_NO_FATAL_FAILURE(checkGeometry(buildingMesh(b, false), env, true));
    omg::Mesh proxy;
    appendBuildingProxy(proxy, b, false);
    proxy.finalize();
    ASSERT_NO_FATAL_FAILURE(checkGeometry(proxy, env, true));
    total.add(b, env, p);
    uses[unsigned(b.use)].add(b, env, p);
  }
  constexpr const char *names[]{"House",  "Apartment", "Shop",
                                "Office", "Factory",   "Civic"};
  for (unsigned i = 0; i < 6; ++i)
    if (uses[i].buildings)
      uses[i].report(names[i]);
  total.report("TOTAL");
  std::cout << "entered=" << entered << " gables=" << blank
            << " sparse=" << sparse << " alleys=" << neighbors
            << " corners=" << corners
            << " displayViolations=" << displayViolations << std::endl;
  EXPECT_EQ(entered, survey.buildings.size());
  EXPECT_GT(neighbors, 0u);
  EXPECT_GT(sparse, 0u);
  EXPECT_GT(blank, neighbors);
  // With this seed no surveyed side faces a public cross street.
  EXPECT_EQ(corners, 0u);
  EXPECT_EQ(total.lowSide, 0u);
  EXPECT_EQ(displayViolations, 0u);
  EXPECT_EQ(total.dark, 0u);
  EXPECT_LT(total.three * 5, total.rooms);
  for (auto type : {Use::House, Use::Apartment, Use::Shop, Use::Office}) {
    auto &u = uses[unsigned(type)];
    ASSERT_GT(u.rooms, 0u);
    double wwr = u.glass / u.wallArea;
    EXPECT_LT(wwr, .31);
    EXPECT_LT(u.three * 5, u.rooms);
    if (type == Use::House || type == Use::Apartment) {
      EXPECT_GE(wwr, .15);
      EXPECT_LE(wwr, .30);
      EXPECT_GE(u.width / u.front, .32);
      EXPECT_LE(u.width / u.front, .44);
    }
  }
}
TEST(PlanetGlazing, SurveySaveMigration) {
  auto world = planSettlements({});
  auto place = std::ranges::max_element(world.places, {}, &Place::residents);
  Request request{};
  request.config = world.local(place->id);
  request.deferPavement = true;
  request.planetFacades = true;
  auto lease = std::make_shared<Snapshot>(generate(request));
  const auto seed = world.config.world.seed;
  auto site = walkable::trySelectPlayableSite(*lease, seed).value();
  std::vector<walkable::StreetProp> props;
  walkable::PlanetCity district(site, lease, place->id, seed, props,
                                [](walkable::Point) { return true; });
  ASSERT_TRUE(district.visitHome({}, "living_room"));
  omg::planet::DistrictState save;
  district.capture(save);
  const auto &survey = district.weatherSurvey();
  auto old =
      *std::ranges::find(survey.buildings, *save.building, &Building::id);
  old.walls.reset();
  auto prior = layout(old, survey.utilities, std::cref(*survey.grid)).value();
  const auto &now = district.floorPlan(old.id);
  auto match = std::ranges::find_if(prior.windows, [&](auto &w) {
    return w.operable && std::ranges::any_of(now.windows, [&](auto &n) {
             return n.room == w.room && n.wall == w.wall;
           });
  });
  ASSERT_NE(match, prior.windows.end());
  auto legacy = save;
  legacy.layout = site.surveyLayout;
  ASSERT_NO_THROW(legacy.rooms = initial(prior, {}).air);
  legacy.windows.assign(prior.windows.size(), 0.);
  legacy.windows[match - prior.windows.begin()] = 1.;
  ASSERT_NO_THROW(district.restore(legacy, {}));
  omg::planet::DistrictState migrated;
  district.capture(migrated);
  EXPECT_EQ(migrated.layout, save.layout);
  EXPECT_EQ(std::ranges::count(migrated.windows, 1.), 1);
  for (size_t i = 0; i < now.windows.size(); ++i)
    if (migrated.windows[i]) {
      EXPECT_EQ(now.windows[i].wall, match->wall);
      EXPECT_EQ(now.windows[i].room, match->room);
    }
  for (size_t i = 0; i < now.rooms.size(); ++i)
    EXPECT_EQ(migrated.rooms[i].glazing, save.rooms[i].glazing);
  // An older save may have the same window count but a different glass area.
  migrated.rooms.front().glazing+=.125;
  migrated.rooms.front().conductance+=1.;
  ASSERT_NO_THROW(district.restore(migrated, {}));
  omg::planet::DistrictState again;
  district.capture(again);
  EXPECT_EQ(again.windows, migrated.windows);
  EXPECT_EQ(again.rooms.front().glazing, save.rooms.front().glazing);
  EXPECT_EQ(again.rooms.front().conductance, save.rooms.front().conductance);
  migrated.windows.pop_back();
  EXPECT_THROW(district.restore(migrated, {}), std::invalid_argument);
}
} // namespace
