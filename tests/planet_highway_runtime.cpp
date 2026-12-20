#include "engine/planet/coordinates.hpp"
#include "game/runtime/highway_stream.hpp"
#include "game/runtime/planet_city.hpp"
#include "game/runtime/planet_physics.hpp"
#include "game/runtime/planet_water.hpp"
#include <chrono>
#include <gtest/gtest.h>
#include <iostream>

namespace {
using namespace omg::planet;
namespace city = omg::city;
namespace walk = omg::settlement::walkable;
namespace p = omg::physics;
using D = glm::dvec3;
using Node = city::HighwayStation;

// Exercise each step against the same committed stitched cover and
// asynchronously cooked pavement that the planet session uses. Never reposition
// the controller.
void traverse(const Definition &world,
              std::shared_ptr<const HighwayAtlas> atlas,
              std::span<const Node> course, std::string_view label, bool rail) {
  omg::TaskSystem workers(3);
  omg::ResourceManager resources(workers);
  TileStream tiles(
      resources, world, 16, 32, 128,
      [atlas](const Definition &def, Patch patch) {
        auto tile = playableTerrain(def, patch);
        atlas->grade(tile);
        return tile;
      },
      "crossing/");
  HighwayStream roads(workers, world, atlas);
  std::optional<Tile> current;
  auto settle = [&](D where) {
    auto tile = locate(glm::normalize(where), 17);
    if (tile == current)
      return;
    current = tile;
    std::vector<Request> request;
    for (int y = -1; y <= 1; ++y)
      for (int x = -1; x <= 1; ++x)
        request.push_back(
            {{{tile.face, 17, tile.x + x, tile.y + y}, 0}, 1., 0});
    auto until = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    do {
      tiles.update(request);
      tiles.submitted();
      roads.update(where, 500.);
      std::this_thread::yield();
    } while ((!tiles.settled() || !roads.settled()) &&
             std::chrono::steady_clock::now() < until);
    ASSERT_TRUE(tiles.settled() && roads.settled());
    ASSERT_LE(roads.work().active,48u);
    ASSERT_LE(roads.work().bytes,192ull<<20);
    for(const auto &page:atlas->query(where,320.)) {
      const auto &s=page.slice;
      for(auto i=s.first;i<s.last;++i) {
        const auto &a=s.nodes[i],&b=s.nodes[i+1];
        D v=glm::normalize(glm::cross(a.tangent,a.up));
        for(double sign:{-1.,0.,1.}) {
          const auto q=glm::mix(a.position,b.position,.5)+v*(sign*a.halfWidth);
          ASSERT_TRUE(roads.reserved(q,.2))<<label<<" page="<<page.key;
        }
      }
    }
  };
  auto lane = [](const Node &n) {
    return n.position + glm::normalize(glm::cross(n.tangent, n.up)) *
                            std::min(3., .48 * n.halfWidth);
  };
  auto start = lane(course.front());
  ASSERT_NO_FATAL_FAILURE(settle(start));
  auto hit = roads.deck(start, .6);
  ASSERT_TRUE(hit);
  PlanetPhysics actor(world, tiles, *hit, course.front().tangent, roads.cover(),
                      LandingCargo::none);
  unsigned tick = 0;
  SurfaceInput input{.forward = 1, .sprint = true};
  auto advance = [&](D direction) {
    const auto &pose = actor.current();
    D f = pose.forward, up = pose.up;
    const double yaw = std::atan2(glm::dot(glm::cross(f, direction), up),
                                  glm::dot(f, direction));
    input.yaw = {++tick, input.yaw.radians + yaw};
    ASSERT_EQ(actor.step(input), p::CharacterStepStatus::advanced)
        << label << " tick " << tick;
    ASSERT_EQ(actor.committed().support, p::Support::grounded)
        << label << " tick " << tick;
  };
  for (unsigned i = 1; i < course.size(); ++i) {
    auto a = lane(course[i - 1]), b = lane(course[i]);
    const auto forward = glm::normalize(b - a);
    unsigned limit = unsigned(glm::distance(a, b) * 16.) + 90;
    auto first = tick;
    while (glm::dot(b - actor.current().foot, forward) > .12) {
      ASSERT_LT(tick - first, limit)
          << label << " stalled at " << i << " remaining "
          << glm::distance(b, actor.current().foot);
      if (tick % 60 == 0) {
        ASSERT_NO_FATAL_FAILURE(settle(actor.current().foot));
        actor.sync(tiles, roads.cover());
      }
      auto remaining = b - actor.current().foot;
      auto target =
          remaining - forward * std::max(0., glm::dot(remaining, forward) - 2.);
      ASSERT_NO_FATAL_FAILURE(advance(target));
    }
    ASSERT_LT(glm::distance(actor.current().foot, b), .8)
        << label << " segment " << i;
  }
  if (rail) {
    auto &end = course.back();
    auto across = glm::normalize(glm::cross(end.tangent, end.up));
    for (unsigned i = 0; i < 200; ++i)
      ASSERT_NO_FATAL_FAILURE(advance(across));
    auto lateral = glm::dot(actor.current().foot - end.position, across);
    EXPECT_LT(lateral, end.halfWidth);
    EXPECT_GT(lateral, end.halfWidth - 1.8);
  }
  auto work = roads.work();
  std::cout << label << " steps=" << tick << " walked_m=" << actor.walked()
            << " pages=" << work.built
            << " mesh_ms=" << work.meshMs / work.built
            << " cook_ms=" << work.cookMs / work.built << std::endl;
  roads.update(actor.current().foot, 0.);
  EXPECT_TRUE(roads.cover().chunks.empty());
  EXPECT_EQ(roads.work().bytes, 0u);
  EXPECT_FALSE(roads.reserved(start,1.));
}

TEST(PlanetHighwayRuntime, StreetBridgeAndBoreOnFoot) {
  auto plan = city::planSettlements();
  city::planHighways(plan);
  auto network = plan.transport.highways;
  auto &world = plan.config.world;
  auto global = std::make_shared<HighwayAtlas>(network);
  for (auto kind : {city::Crossing::RiverBridge, city::Crossing::Tunnel}) {
    std::vector<Node> path;
    for (auto &route : network->routes) {
      if (route.edge.road != city::Road::Highway)
        continue;
      for (auto &s : route.structures) {
        if (s.kind != kind || s.meters < 270. || s.meters > 650. ||
            s.first < 2 || s.last + 2 >= route.nodes.size())
          continue;
        if (route.nodes[s.first].incoming != city::Crossing::Surface ||
            route.nodes[s.last + 1].incoming != city::Crossing::Surface)
          continue;
        path.assign(route.nodes.begin() + s.first - 1,
                    route.nodes.begin() + s.last + 2);
        break;
      }
      if (!path.empty())
        break;
    }
    ASSERT_FALSE(path.empty());
    const bool river = kind == city::Crossing::RiverBridge;
    if (river) {
      auto middle = path.size() / 2;
      ASSERT_NO_FATAL_FAILURE(traverse(world, global,
                                       std::span(path).first(middle + 1),
                                       "river-rail", true));
    }
    ASSERT_NO_FATAL_FAILURE(
        traverse(world, global, path, river ? "river" : "tunnel", false));
  }
  constexpr city::Id place = 14891676709917541022ull;
  city::Request request{};
  request.config = plan.local(place);
  request.deferPavement = request.planetFacades = true;
  auto survey = std::make_shared<city::Snapshot>(city::generate(request));
  auto site = walk::trySelectPlayableSite(*survey, world.seed);
  ASSERT_TRUE(site);
  std::vector<walk::StreetProp> props;
  walk::PlanetCity cityView(*site, survey, place, world.seed, props,
                            [](walk::Point) { return true; });
  cityView.attachHighways(world, *network);
  auto portals = cityView.portals();
  ASSERT_FALSE(portals.empty());
  auto atlas = std::make_shared<HighwayAtlas>(network, portals,
                                              cityView.weatherSurvey());
  auto &ramp = *std::ranges::max_element(
      portals, {}, [](auto &p) { return p.ramp.back().halfWidth; });
  ASSERT_EQ(ramp.road, city::Road::Highway);
  auto route = cityView.outbound(*network, ramp.junction, ramp.neighbour);
  ASSERT_TRUE(route);
  auto &path = route->alignment;
  path.resize(ramp.ramp.size() + 2);
  auto start = path.front();
  start.position -= start.tangent * 9.;
  path.insert(path.begin(), start);
  auto &shared = ramp.ramp.back();
  std::map<std::pair<bool, unsigned>, int> edges;
  unsigned seams = 0;
  for (auto page : atlas->query(shared.position, 3000.)) {
    auto &s = page.slice;
    if (s.id != ramp.corridor)
      continue;
    for (unsigned i = s.first; i < s.last; ++i) {
      ASSERT_EQ(++edges[std::make_pair(s.ramp, i)], 1);
      if (!s.ramp)
        ASSERT_TRUE(ramp.fromStart ? i >= ramp.join : i < ramp.join);
    }
    for (auto i : {s.first, s.last})
      if (s.nodes[i].position == shared.position) {
        ++seams;
        EXPECT_EQ(s.nodes[i].halfWidth, shared.halfWidth);
        EXPECT_NEAR(
            s.uvOrigin + s.uvSign * s.nodes[i].distance,
            network->routes[network->connections(place)[&ramp - portals.data()]]
                .nodes[ramp.join]
                .distance,
            .0001);
      }
  }
  EXPECT_EQ(seams, 2u);
  ASSERT_NO_FATAL_FAILURE(
      traverse(world, atlas, path, "street-ramp-highway", false));
}
} // namespace
