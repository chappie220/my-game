#include "engine/settlement/regional_stream.hpp"
#include "engine/settlement/scenarios.hpp"
#include <algorithm>
#include <future>
#include <gtest/gtest.h>
#include <set>
namespace omg::city {
namespace {
using Plan = std::shared_ptr<const GlobalPlan>;
Plan example() {
  static auto world = std::make_shared<const GlobalPlan>(planSettlements());
  return world;
}
TEST(RegionalStream, EveryLinkHasOneOwnerAndTwoPagesShareThePort) {
  auto plan = example();
  TaskSystem workers(2);
  ResourceManager catalog(workers);
  RegionalStream stream(catalog, plan);
  ASSERT_EQ(stream.active().detail(), Detail::Global);
  std::map<Id, unsigned> nodes, corridors;
  std::set<Id> links, places;
  for (unsigned i = 0; i < plan->regions.size(); ++i) {
    stream.request(i, RegionalStream::regionalMeters);
    auto v = stream.wait();
    ASSERT_EQ(v.detail(), Detail::Regional);
    EXPECT_EQ(v.page->profile.id, plan->regions[i].id);
    EXPECT_EQ(v.page->policy.identity, plan->policies[i].identity);
    EXPECT_EQ(v.page->agriculture.scores, plan->agriculture[i].scores);
    EXPECT_EQ(v.page->land.farmland, plan->land[i].farmland);
    auto &n = v.page->access;
    for (auto &node : n.nodes)
      ++nodes[node.id];
    for (auto &place : v.page->places) {
      EXPECT_EQ(place.region, i);
      EXPECT_TRUE(places.insert(place.id).second);
      EXPECT_TRUE(std::ranges::contains(n.nodes, place.id, &AccessNode::id));
    }
    for (auto &e : n.links) {
      ASSERT_LT(e.a, n.nodes.size());
      ASSERT_LT(e.b, n.nodes.size());
      EXPECT_TRUE(links.insert(e.id).second);
      if (e.corridor) {
        EXPECT_TRUE(std::ranges::contains(v.page->corridors, e.corridor,
                                          &Corridor::id));
      }
    }
    for (auto &c : v.page->corridors) {
      EXPECT_TRUE(c.a == i || c.b == i);
      EXPECT_TRUE(
          std::ranges::contains(n.nodes, derive(c.id, 821), &AccessNode::id));
      ++corridors[c.id];
    }
  }
  EXPECT_EQ(places.size(), plan->places.size());
  for (auto &c : plan->transport.corridors)
    EXPECT_EQ(corridors[c.id], 2u);
  for (auto &n : stream.network().nodes)
    EXPECT_EQ(nodes[n.id], n.kind == AccessKind::Boundary ? 2u : 1u);
  for (auto &e : stream.network().links)
    EXPECT_TRUE(links.contains(e.id));
}
TEST(RegionalStream, ReverseOrderAndFifoEvictionKeepBoundaryIdentities) {
  auto plan = example();
  TaskSystem workers(2);
  ResourceManager catalog(workers);
  auto c = std::ranges::find_if(plan->transport.corridors, [&](auto &e) {
    return plan->regions[e.a].tile.face != plan->regions[e.b].tile.face;
  });
  ASSERT_NE(c, plan->transport.corridors.end());
  RegionalView kept;
  {
    RegionalStream forward(catalog, plan), reverse(catalog, plan);
    auto get = [](RegionalStream &s, unsigned region) {
      s.request(region, 10000.);
      return s.wait().page;
    };
    auto a = get(forward, c->a), b = get(reverse, c->b);
    auto port = derive(c->id, 821);
    auto atPort = [port](const auto &p) {
      auto it = std::ranges::find(p->access.nodes, port, &AccessNode::id);
      if (it == p->access.nodes.end())
        throw std::logic_error("missing portal");
      return it->up;
    };
    EXPECT_EQ(atPort(a), atPort(b));
    EXPECT_EQ(a, get(forward, c->a));
    auto a2 = get(reverse, c->a);
    EXPECT_EQ(atPort(a2), atPort(a));
    EXPECT_EQ(atPort(get(forward, c->b)), atPort(b));
    for (unsigned i = 0; i < RegionalStream::capacity + 2; ++i)
      if (i != c->a && i != c->b)
        get(forward, i);
    auto a3 = get(forward, c->a);
    EXPECT_NE(a, a3);
    EXPECT_EQ(atPort(a3), atPort(a));
    ASSERT_EQ(a->access.links.size(), a3->access.links.size());
    for (unsigned i = 0; i < a->access.links.size(); ++i)
      EXPECT_EQ(a->access.links[i].id, a3->access.links[i].id);
    kept = forward.active();
  }
  EXPECT_EQ(kept.page->profile.id, plan->regions[c->a].id);
}
TEST(RegionalStream, CoalescedCancellationAndFailedSurveyDoNotReplaceTheView) {
  auto plan = example();
  TaskSystem workers(1);
  ResourceManager catalog(workers);
  RegionalStream one(catalog, plan), two(catalog, plan);
  std::promise<void> ready;
  auto task =
      workers.submit([gate = ready.get_future().share()] { gate.wait(); });
  one.request(0, 10000.);
  two.request(0, 10000.);
  EXPECT_FALSE(one.poll());
  one.cancel();
  one.request(1, 10000.);
  one.request(2, 10000.);
  EXPECT_FALSE(two.poll());
  ready.set_value();
  task.get();
  auto old = one.wait();
  EXPECT_EQ(old.page->region, 2u);
  EXPECT_EQ(two.wait().page->region, 0u);
  EXPECT_THROW(one.request(1, -1.), std::invalid_argument);
  EXPECT_THROW(one.request(unsigned(plan->regions.size()), 0.),
               std::out_of_range);
  Request bad{};
  bad.config = plan->landscape(0);
  EXPECT_THROW(one.request(1, 0., bad), std::invalid_argument);
  bad.block = Id{42};
  bad.layers = Lots;
  one.request(0, 0., bad);
  EXPECT_THROW(one.wait(), std::out_of_range);
  EXPECT_EQ(one.active().page, old.page);
  EXPECT_TRUE(one.poll());
  one.request(0, RegionalStream::regionalMeters + 1);
  EXPECT_EQ(one.active().detail(), Detail::Global);
}
TEST(RegionalStream, NearEditsAreScopedAndFarViewsHaveNoLocalGeometry) {
  auto &s = study("gx-valley");
  auto plan = std::make_shared<const GlobalPlan>(planSettlements(s.config()));
  TaskSystem workers(2);
  ResourceManager catalog(workers);
  RegionalStream stream(catalog, plan);
  stream.request(s.region, RegionalStream::localMeters);
  auto base = stream.wait();
  ASSERT_EQ(base.detail(), Detail::Local);
  ASSERT_FALSE(base.local->buildings.empty());
  auto &b = base.local->buildings.front();
  Request r{};
  auto center = std::ranges::find(plan->centers, s.region, &Center::region);
  ASSERT_NE(center, plan->centers.end());
  r.config = plan->local(center->id);
  r.edits = {r.config.key(), 1, {{b.parcel, {true, 0}}}};
  stream.request(s.region, 0., r);
  auto edited = stream.wait();
  EXPECT_FALSE(
      std::ranges::contains(edited.local->buildings, b.id, &Building::id));
  EXPECT_EQ(base.page, edited.page);
  stream.request(s.region, RegionalStream::localMeters + 1);
  EXPECT_EQ(stream.wait().detail(), Detail::Regional);
  stream.request(s.region, 0.);
  EXPECT_EQ(stream.wait().local, base.local);
  auto polar = study("polar").region;
  stream.request(polar, 0.);
  auto ice = stream.wait();
  EXPECT_TRUE(ice.local->buildings.empty());
  EXPECT_TRUE(ice.page->places.empty());
}
TEST(RegionalStream, ReservedPopulationNeverReusesThePageOfAnIdentityOverride) {
  GlobalConfig a, b;
  a.identities = {{885, Identity::Guangdong}, {886, Identity::Zhuhai}};
  b.regionalPopulation = {{5, 10}};
  auto normal = std::make_shared<const GlobalPlan>(planSettlements(a));
  auto reserved = std::make_shared<const GlobalPlan>(planSettlements(b));
  TaskSystem workers(2);
  for (bool reverse : {false, true}) {
    ResourceManager catalog(workers);
    RegionalStream first(catalog, reverse ? reserved : normal);
    RegionalStream second(catalog, reverse ? normal : reserved);
    first.request(5, 5000.);
    auto x = first.wait();
    second.request(5, 5000.);
    auto y = second.wait();
    EXPECT_NE(x.page, y.page);
    if (reverse)
      std::swap(x, y);
    ASSERT_FALSE(x.page->places.empty());
    ASSERT_EQ(y.page->places.size(), 1u);
    EXPECT_GT(x.page->places.front().residents, 10u);
    EXPECT_EQ(y.page->places.front().residents, 10u);
  }
}
TEST(RegionalStream, SimultaneousSurveysWithDifferentBridgeCountsAreIsolated) {
  GlobalConfig config;
  config.level = 2;
  auto baseline = planSettlements(config);
  ASSERT_FALSE(baseline.transport.corridors.empty());
  auto updated = baseline;
  auto &road = updated.transport.corridors.front();
  ++road.bridges;
  auto region = road.a;
  TaskSystem workers(2);
  ResourceManager catalog(workers);
  RegionalStream old(catalog,
                     std::make_shared<const GlobalPlan>(std::move(baseline)));
  RegionalStream revised(
      catalog, std::make_shared<const GlobalPlan>(std::move(updated)));
  old.request(region, 5000.);
  revised.request(region, 5000.);
  auto a = old.wait(), b = revised.wait();
  ASSERT_FALSE(a.page->corridors.empty());
  ASSERT_FALSE(b.page->corridors.empty());
  EXPECT_EQ(a.page->corridors.front().id, b.page->corridors.front().id);
  EXPECT_EQ(a.page->corridors.front().bridges + 1,
            b.page->corridors.front().bridges);
}
} // namespace
} // namespace omg::city
