#include "engine/settlement/roads.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <map>
#include <set>

namespace omg::city {
namespace {
Request city(const char *name) {
  Request r{};
  r.config = scenario(name);
  r.config.rings = 4;
  r.config.kind = Kind::Urban;
  r.deferPavement = true;
  return r;
}
// Count close matches in adjoining massing, independently of paint, use
// and roof accessories. A pair may count twice if mutually nearest.
void checkNeighbours(const Snapshot &s) {
  ASSERT_GT(s.buildings.size(), 1u);
  unsigned matches = 0;
  for (auto &b : s.buildings) {
    auto nearest = std::ranges::min_element(s.buildings, {}, [&](auto &n) {
      if (n.id == b.id)
        return std::numeric_limits<double>::infinity();
      return glm::distance(b.footprint[0] + b.footprint[2],
                           n.footprint[0] + n.footprint[2]);
    });
    auto dimension = [](auto &house, unsigned i) {
      return glm::distance(house.footprint[0], house.footprint[i]);
    };
    if (nearest->floors == b.floors &&
        std::abs(dimension(*nearest, 1) - dimension(b, 1)) <= 2 &&
        std::abs(dimension(*nearest, 3) - dimension(b, 3)) <= 2)
      ++matches;
  }
  EXPECT_LT(matches * 100, s.buildings.size() * 16);
}
bool separated(const Polygon &a, const Polygon &b, double margin) {
  for (size_t i = 0; i < a.size(); ++i) {
    auto d = glm::normalize(a[(i + 1) % a.size()] - a[i]);
    if (std::ranges::all_of(b, [&](Point q) {
          return glm::dot(q - a[i], Point(-d.y, d.x)) <= -margin + 1e-6;
        }))
      return true;
  }
  return false;
}
TEST(CityMorphology, FrontagesKeepFullConflictAndSightEnvelopeClear) {
  auto s = generate(city("plain"));
  checkNeighbours(s);
  std::map<Id, const Parcel *> lots;
  std::set<Form> forms;
  unsigned bays = 0, retries = 0, towers = 0;
  unsigned outside = 0, deep = 0, nearCross = 0;
  std::set<Id> strips;
  for (auto &block : s.blocks.blocks) {
    if (!block.openFrontage)
      continue;
    ASSERT_EQ(block.edges.size(), 1u);
    strips.insert(block.id);
    for (auto &other : s.blocks.blocks)
      if (block.id != other.id) {
        EXPECT_TRUE(separated(block.boundary, other.boundary, 0.) ||
                    (other.openFrontage &&
                     separated(other.boundary, block.boundary, 0.)));
      }
  }
  std::set<std::tuple<Use, unsigned, long, long>> envelopes;
  for (auto &p : s.parcels) {
    lots[p.id] = &p;
    forms.insert(p.form);
    EXPECT_EQ(p.buildable.empty(), p.form == Form::Park);
    EXPECT_NEAR(glm::length(p.access - (p.boundary[0] + p.boundary[1]) * .5),
                0., 1e-6);
    const auto &e = s.graph.edges.at(p.edge);
    EXPECT_NE(e.road, Road::Highway);
    if (p.form != Form::Park)
      EXPECT_NE(e.road, Road::Path);
    else {
      auto garden = s.utilities.nearby(Service::Park, p.access);
      ASSERT_NE(garden, nullptr);
      EXPECT_EQ(garden->center, p.access);
    }
    if (strips.contains(p.block)) {
      auto strip = std::ranges::find(s.blocks.blocks, p.block, &Block::id);
      ASSERT_NE(strip, s.blocks.blocks.end());
      for (auto q : p.boundary)
        for (auto *polygon : {&strip->boundary, &s.site.layout.boundary})
          for (size_t i = 0; i < polygon->size(); ++i) {
            auto a = polygon->at(i),
                 d = polygon->at((i + 1) % polygon->size()) - a;
            EXPECT_GE(glm::dot(q - a, Point(-d.y, d.x)), -1e-6);
          }
    }
    double d = 1e9;
    for (size_t i = 1; i < e.line.size(); ++i) {
      auto a = e.line[i - 1], delta = e.line[i] - a;
      d = std::min(
          d,
          glm::distance(p.access, a + std::clamp(glm::dot(p.access - a, delta) /
                                                     glm::dot(delta, delta),
                                                 0., 1.) *
                                          delta));
    }
    EXPECT_NEAR(d, e.width * .5 + .6, 1.e-6);
    for (auto &j : s.graph.intersections) {
      EXPECT_TRUE(separated(j.exclusion, p.boundary, .2999))
          << p.id << " " << j.id;
    }
  }
  for (auto form : {Form::OldTown, Form::Housing, Form::Boulevard, Form::Tower,
                    Form::Civic, Form::Park})
    EXPECT_TRUE(forms.contains(form));
  ASSERT_GT(s.buildings.size(), 100u);
  for (auto &b : s.buildings) {
    const auto &p = *lots.at(b.parcel);
    EXPECT_NE(p.form, Form::Park);
    auto &q = b.footprint;
    auto center = (q[0] + q[2]) * .5;
    bool inside = true;
    for (auto &road : s.graph.edges)
      for (size_t i = 1; i < road.line.size(); ++i) {
        auto a = road.line[i - 1], v = road.line[i] - a;
        double t = std::clamp(glm::dot(center - a, v) / glm::dot(v, v), 0., 1.);
        if (glm::distance(center, a + t * v) < 16. + road.width * .5)
          inside = false;
      }
    outside += strips.contains(p.block);
    deep += !strips.contains(p.block) && inside;
    nearCross += std::ranges::any_of(s.graph.intersections, [&](auto &j) {
      return (j.kind == Junction::Cross || j.kind == Junction::Roundabout) &&
             glm::distance(center, s.graph.nodes.at(j.node).p) <= 25.;
    });
    double width = glm::length(q[0] - q[1]), depth = glm::length(q[1] - q[2]);
    envelopes.emplace(b.use, b.floors, std::lround(width), std::lround(depth));
    if (b.floors >= 12) {
      EXPECT_GE(std::min(width, depth), 12.);
      EXPECT_FALSE(b.serviceBay.empty());
      ++towers;
    }
    if (!b.serviceBay.empty()) {
      EXPECT_TRUE(separated(b.serviceBay, q, .3));
      ++bays;
    }
    retries += b.attempt != 0;
    EXPECT_EQ(b.entrance, (q[0] + q[1]) * .5);
    for (auto &j : s.graph.intersections)
      EXPECT_TRUE(separated(j.exclusion, q, p.setback) ||
                  separated(q, j.exclusion, p.setback));
    for (auto &other : s.buildings)
      if (b.id < other.id) {
        EXPECT_TRUE(separated(q, other.footprint, 2.59) ||
                    separated(other.footprint, q, 2.59));
      }
  }
  EXPECT_GT(outside, 8u);
  EXPECT_GT(deep, 10u);
  EXPECT_LT(nearCross * 10, s.buildings.size());
  EXPECT_GT(towers, 5u);
  EXPECT_GT(retries, 0u);
  EXPECT_GT(bays, towers);
  EXPECT_GT(envelopes.size() * 4, s.buildings.size() * 3);
}
TEST(CityMorphology, CoastalAndMountainGardensFollowTheSurvey) {
  for (auto name : {"bay", "mountain", "flood"}) {
    auto s = generate(city(name));
    checkNeighbours(s);
    auto expected = std::string_view(name) == "mountain" ? Form::Hillside
                                                         : Form::Waterfront;
    std::set<Id> exposed, gardens;
    for (auto &p : s.parcels) {
      if (p.form == expected)
        exposed.insert(p.block);
      if (p.form == Form::Park)
        gardens.insert(p.block);
    }
    ASSERT_FALSE(exposed.empty());
    for (auto b : exposed)
      EXPECT_TRUE(gardens.contains(b));
    auto &g = s.graph;
    for (auto &e : g.edges)
      for (size_t k = 1; k < e.line.size(); ++k) {
        Point a = e.line[k - 1], b = e.line[k];
        unsigned n = unsigned(std::ceil(glm::length(b - a) / 1.5));
        for (unsigned i = 0; i <= n; ++i) {
          auto p = (*s.grid)(glm::mix(a, b, double(i) / n));
          EXPECT_LT(p.flood, .8);
          EXPECT_LT(p.water, .5);
          EXPECT_LT(p.river, .5);
        }
      }
  }
}
TEST(CityMorphology, IsolatedBlockAndReverseParcelOrderPreserveGroup) {
  auto r = city("plain");
  auto s = generate(r);
  auto tower =
      std::ranges::find_if(s.buildings, [](auto &b) { return b.floors >= 12; });
  ASSERT_NE(tower, s.buildings.end());
  auto parcel = std::ranges::find(s.parcels, tower->parcel, &Parcel::id);
  ASSERT_NE(parcel, s.parcels.end());
  r.block = parcel->block;
  r.layers = Buildings | Lots;
  auto local = generate(r);
  std::ranges::reverse(local.parcels);
  auto reversed = construct(s.site.layout, local.parcels, std::cref(*s.grid));
  ASSERT_EQ(local.buildings.size(), reversed.size());
  ASSERT_FALSE(reversed.empty());
  for (size_t i = 0; i < reversed.size(); ++i) {
    auto &b = local.buildings[i];
    auto full = std::ranges::find(s.buildings, b.id, &Building::id);
    ASSERT_NE(full, s.buildings.end());
    EXPECT_EQ(full->footprint, b.footprint);
    EXPECT_EQ(full->serviceBay, b.serviceBay);
    EXPECT_EQ(full->height, b.height);
    EXPECT_EQ(b.footprint, reversed[i].footprint);
  }
}
} // namespace
} // namespace omg::city
