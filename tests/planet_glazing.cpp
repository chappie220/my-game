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
  for (const auto &v : m.vertices)
    if (v.metalRough.y < 0)
      panes.push_back(v.position);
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
  EXPECT_GE(entered, 160u);
  EXPECT_GT(neighbors, 0u);
  EXPECT_GT(sparse, 0u);
  EXPECT_GT(corners, 0u);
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
} // namespace
