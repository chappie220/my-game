#include "game/runtime/planet_interchange.hpp"
#include "engine/settlement/contact.hpp"
#include "engine/settlement/paving_surface.hpp"
#include "engine/settlement/roads.hpp"
#include "game/runtime/planet_city.hpp"
#include "game/runtime/street_furniture.hpp"
#include <gtest/gtest.h>
#include <iostream>

namespace {
using namespace omg;
using city::Point;
namespace walk = settlement::walkable;

// Independent footprint audit. Distance to a closed rectangle is convex on
// each chord. Samples spaced <= 0.4 m with 0.2 m padding bound the entire swept
// road, not only isolated centreline stations.
struct Footprint {
  Point corner, u, v, size;
  double distance(Point x) const {
    Point xy{glm::dot(x - corner, u), glm::dot(x - corner, v)};
    return glm::distance(xy, glm::clamp(xy, Point(0), size));
  }
};
Footprint footprint(Point a, Point b, Point d) {
  return {a,
          glm::normalize(b - a),
          glm::normalize(d - a),
          {glm::distance(b, a), glm::distance(d, a)}};
}

void audit(const city::GlobalPlan &plan,
           const city::ContinentalNetwork &network, city::Id place) {
  SCOPED_TRACE(place);
  city::Request request{};
  request.config = plan.local(place);
  request.deferPavement = request.planetFacades = true;
  auto lease = std::make_shared<city::Snapshot>(city::generate(request));
  auto &world = plan.config.world;
  auto site = walk::trySelectPlayableSite(*lease, world.seed);
  ASSERT_TRUE(site);
  std::vector<walk::StreetProp> props;
  walk::PlanetCity district(*site, lease, place, world.seed, props,
                            [](walk::Point) { return true; });
  const auto &s = district.weatherSurvey();
  const auto &g = s.graph;
  district.attachHighways(world, network);
  auto links = district.portals();
  const auto incident = network.connections(place);
  ASSERT_EQ(links.size(), incident.size());
  ASSERT_FALSE(links.empty());

  std::vector<Footprint> buildings;
  for (auto &b : s.buildings) {
    ASSERT_TRUE(district.homes().lots().contains(b.id));
    ASSERT_FALSE(district.floorPlan(b.id).rooms.empty());
    buildings.push_back(
        footprint(b.footprint[0], b.footprint[1], b.footprint[3]));
  }
  for (auto &lot : site->district.parcels) {
    auto r = lot.footprint;
    auto xy = [&](double x, double y) {
      auto p = site->surveyPoint({x, y});
      return Point{p.x, p.y};
    };
    buildings.push_back(
        footprint(xy(r.x0, r.y0), xy(r.x1, r.y0), xy(r.x0, r.y1)));
  }
  const auto frame =
      planet::Tangent::at(s.site.candidates[*s.site.chosen].up * world.radius);
  auto clear = [&](const city::HighwayStation &a,
                   const city::HighwayStation &b) {
    Point x(frame.local(a.position)), y(frame.local(b.position));
    auto width = std::max(a.halfWidth, b.halfWidth);
    const auto steps = unsigned(std::ceil(glm::distance(x, y) / .4));
    for (auto &box : buildings) {
      if (box.distance(x) > width + glm::distance(x, y) + .2)
        continue;
      for (unsigned k = 0; k <= steps; ++k)
        ASSERT_GT(box.distance(glm::mix(x, y, double(k) / steps)), width + .2);
    }
  };
  const auto frontage =
      std::ranges::find(g.edges, site->surveyRoad, &city::Edge::id);
  ASSERT_NE(frontage, g.edges.end());
  double maxError{}, maxTurn{}, maxGrade{};
  size_t stations{};
  for (size_t i = 0; i < links.size(); ++i) {
    const auto &link = links[i];
    SCOPED_TRACE(link.corridor);
    const auto &road = network.routes.at(incident[i]);
    ASSERT_EQ(link.corridor, road.edge.id);
    ASSERT_EQ(network.towns.at(link.fromStart ? road.edge.b : road.edge.a).id,
              link.neighbour);
    const auto &highway = road.nodes.at(link.join);
    const auto &ramp = link.ramp;
    ASSERT_GE(ramp.size(), 4u);
    auto trip = district.outbound(network,frontage->a,link.neighbour);
    ASSERT_TRUE(trip);
    ASSERT_EQ(trip->streets.nodes.front(),frontage->a);
    ASSERT_EQ(trip->streets.nodes.back(),link.junction);
    auto &path = trip->alignment;
    ASSERT_EQ(path.front().position,ramp.front().position);
    ASSERT_EQ(path[ramp.size()-1].position,highway.position);
    ASSERT_EQ(path.back().position,link.fromStart ? road.nodes.back().position
                                                : road.nodes.front().position);
    ASSERT_NEAR(path.back().distance,link.meters,.001);
    for(size_t j=1;j<path.size();++j) {
      auto delta=path[j].position-path[j-1].position;
      ASSERT_GT(glm::dot(path[j].tangent,delta),0.);
      ASSERT_GT(path[j].distance,path[j-1].distance);
    }
    stations += ramp.size();
    auto &end = ramp.back();
    EXPECT_EQ(link.road, road.edge.road);
    const double remaining =
        link.fromStart ? road.edge.meters - highway.distance : highway.distance;
    EXPECT_NEAR(link.meters, remaining + end.distance, .001);
    // Adjacent spans can share an abutment while having distinct IDs.
    // Subtract the structures removed by the local survey.
    unsigned bridges = road.edge.bridges, tunnels = road.edge.tunnels;
    for (auto &span : road.structures) {
      ASSERT_FALSE(span.first < link.join && span.last > link.join);
      if (link.fromStart ? span.last <= link.join : span.first >= link.join)
        --(span.kind == city::Crossing::Tunnel ? tunnels : bridges);
    }
    for (size_t j = 1; j < ramp.size(); ++j) {
      auto kind = ramp[j].incoming;
      if (kind != city::Crossing::Surface && kind != ramp[j - 1].incoming)
        ++(kind == city::Crossing::Tunnel ? tunnels : bridges);
    }
    EXPECT_EQ(bridges, link.bridges);
    EXPECT_EQ(tunnels, link.tunnels);
    EXPECT_EQ(end.position, highway.position);
    EXPECT_EQ(end.halfWidth, highway.halfWidth);
    const auto tangent = link.fromStart ? highway.tangent : -highway.tangent;
    EXPECT_GT(
        glm::dot(glm::normalize(end.position - ramp[ramp.size() - 2].position),
                 tangent),
        1. - 1.e-10);
    EXPECT_EQ(end.tangent, tangent);
    auto e = std::ranges::find(g.edges, link.street, &city::Edge::id);
    ASSERT_NE(e, g.edges.end());
    ASSERT_TRUE(e->a == link.junction || e->b == link.junction);
    EXPECT_LE(e->road, city::Road::Collector);
    EXPECT_TRUE(std::isfinite(
        city::navigate(g, frontage->a, link.junction, city::Mode::Vehicle)
            .seconds));
    auto start = g.nodes.at(link.junction).p;
    auto roadHit = city::probe(s, start);
    EXPECT_TRUE(roadHit.surface == city::Surface::Intersection ||
                roadHit.surface == city::Surface::Roadway);
    auto expected = frame.planet(glm::dvec3(start, roadHit.elevation));
    maxError =
        std::max(maxError, glm::distance(ramp.front().position, expected));
    EXPECT_LT(glm::distance(ramp.front().position, expected), .001);
    EXPECT_EQ(ramp.front().halfWidth,
              city::RoadSection::surveyed(e->width * .5).lane);
    auto next = e->line[e->a == link.junction ? 1 : e->line.size() - 2];
    auto dir = glm::normalize(start - next);
    auto out = glm::normalize(Point(frame.local(ramp[1].position)) - start);
    EXPECT_GT(glm::dot(dir, out), .999999);
    for (size_t j = 1; j < ramp.size(); ++j) {
      auto &a = ramp[j - 1], &b = ramp[j];
      auto chord = glm::normalize(b.position - a.position);
      auto grade = (glm::length(b.position) - glm::length(a.position)) /
                   planet::arcDistance(a.up, b.up, world.radius);
      EXPECT_NEAR(grade, b.grade, 1.e-8);
      EXPECT_LE(std::abs(grade), .070001);
      maxGrade = std::max(maxGrade, std::abs(grade));
      if (j > 1) {
        auto incoming = glm::normalize(a.position - ramp[j - 2].position);
        EXPECT_GT(glm::dot(chord, incoming), .96);
        maxTurn = std::max(
            maxTurn, std::acos(std::clamp(glm::dot(chord, incoming), -1., 1.)));
      }
      ASSERT_GT(b.distance, a.distance);
      ASSERT_NO_FATAL_FAILURE(clear(a, b));
    }
  }
  // Audit all retained roads in this city's survey, including through routes.
  unsigned otherSegments = 0, retained = 0;
  auto center = frame.planet({0., 0., s.grid.value()({}).height});
  for (auto key : network.query(center, 2. * s.grid->extent())) {
    const auto &page = network.pages[key];
    const auto &route = network.routes[page.route];
    auto link =
        std::ranges::find(links, route.edge.id, &walk::HighwayPortal::corridor);
    for (unsigned i = page.first + 1; i <= page.last; ++i) {
      if (link != links.end() &&
          (link->fromStart ? i <= link->join : i > link->join))
        continue;
      if (link == links.end())
        ++otherSegments;
      ++retained;
      SCOPED_TRACE(route.edge.id);
      ASSERT_NO_FATAL_FAILURE(clear(route.nodes[i - 1], route.nodes[i]));
    }
  }
  std::cout << "place=" << place << " buildings=" << s.buildings.size()
            << " retained=" << retained << " through=" << otherSegments
            << " portals=" << links.size() << " stations=" << stations
            << " max_join_mm=" << maxError * 1000.
            << " max_turn_deg=" << glm::degrees(maxTurn)
            << " grade=" << maxGrade << std::endl;
}

TEST(ContinentalHighways, GradedPlanetCityConnections) {
  auto world = city::planSettlements({});
  city::planHighways(world);
  for (auto id : {14891676709917541022ull, 3007371326487892650ull,
                  13015176010658341220ull})
    ASSERT_NO_FATAL_FAILURE(audit(world, *world.transport.highways, id));
}
} // namespace
