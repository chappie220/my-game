#include "engine/terrain/collision.hpp"
#include "engine/terrain/hydrograph.hpp"
#include "game/runtime/highway_grading.hpp"
#include <chrono>
#include <gtest/gtest.h>
#include <iostream>

namespace omg::planet {
namespace {
using D = glm::dvec3;
using Network = city::ContinentalNetwork;
using Node = city::HighwayStation;

std::vector<HighwaySlice> around(const Network &network, D point) {
    std::vector<HighwaySlice> slices;
    for (auto key : network.query(point, 1500.)) {
        auto &page = network.pages[key];
        auto &r = network.routes[page.route];
        slices.push_back({r.edge.id, r.edge.road, r.nodes, r.structures,
                          page.first, page.last, false, 0., 1.});
    }
    return slices;
}

struct Audit {
    unsigned tiles{}, probes{}, reserved{}, crowns{};
    double gradeMs{};
};

void inspectMouth(const Definition &world, const Network &network, const Node &n,
                  double sign, unsigned stitch, Audit &audit) {
    const D right = glm::normalize(glm::cross(n.tangent, n.up));
    const D inward = sign * glm::cross(n.up, right);
    auto slices = around(network, n.position);
    for (unsigned level = 14; level <= 19; ++level) {
        SCOPED_TRACE(level);
        auto tile = locate(n.up, level);
        auto terrain = generateHydraulic(world, {tile, stitch});
        auto start = std::chrono::steady_clock::now();
        gradeHighways(terrain, slices);
        audit.gradeMs += std::chrono::duration<double, std::milli>(
                             std::chrono::steady_clock::now() - start).count();
        ++audit.tiles;
        const auto &mesh = terrain.mesh;
        ASSERT_EQ(mesh.vertices.size(), terrain.collision.size());
        for (size_t i = 0; i < mesh.indices.size(); i += 3) {
            auto a = mesh.vertices[mesh.indices[i]].position;
            auto b = mesh.vertices[mesh.indices[i + 1]].position;
            auto c = mesh.vertices[mesh.indices[i + 2]].position;
            auto normal = glm::cross(b - a, c - a);
            if (!(glm::dot(normal, glm::vec3(n.up)) > 0.f))
                FAIL() << "degenerate or reversed face " << i / 3;
        }
        for (double x = 1. - n.halfWidth; x < n.halfWidth; x += 3.) {
            // Walk the two lips of the actual cut. Test vehicle clearances
            // relative to the tangent at the mouth, allowing for 7% grade.
            for (double y : {-12., -4., -.1, .1, 4., 12.}) {
                const auto p = n.position + right * x + inward * y;
                if (tile != locate(glm::normalize(p), level))
                    continue;
                auto hit = raycast(terrain, p + n.up * 400., -n.up, 800.);
                ASSERT_TRUE(hit) << x << " " << y;
                ++audit.probes;
                const double z = 400. - hit->distance;
                if (y > 0.) {
                    EXPECT_GT(z, 8.55 - .07 * y);
                } else {
                    EXPECT_LT(z, .07 * std::abs(y));
                    for (double radius : {.2, 1., 3.}) {
                        ASSERT_TRUE(highwayReserve(hit->position, radius, slices));
                        ++audit.reserved;
                    }
                }
            }
        }
    }
}

TEST(PlanetHighwayRuntime, PortalEarthworks) {
    auto plan = city::planSettlements();
    city::planHighways(plan);
    const auto &network = *plan.transport.highways;
    const auto &world = plan.config.world;
    Audit audit;
    unsigned tunnels = 0;
    for (const auto &route : network.routes) {
        SCOPED_TRACE(route.edge.id);
        for (const auto &s : route.structures) {
            if (s.kind != city::Crossing::Tunnel)
                continue;
            SCOPED_TRACE(s.first);
            auto &a = route.nodes[s.first], &b = route.nodes[s.last];
            inspectMouth(world, network, a, 1., tunnels % 16, audit);
            inspectMouth(world, network, b, -1., tunnels % 16, audit);

            // Mature roots on a real buried section remain allowed. Probe
            // actual terrain, not a fabricated elevation above the road.
            for (unsigned i = s.first + 1; i < s.last; ++i) {
                const Node &node = route.nodes[i];
                if (node.distance - a.distance < 60. || b.distance - node.distance < 60.)
                    continue;
                auto terrain = generateHydraulic(world, {locate(node.up, 19), 0});
                auto slices = around(network, node.position);
                gradeHighways(terrain, slices);
                const auto roof = ground(world, terrain, node.up);
                ASSERT_TRUE(roof);
                if (glm::dot(roof->position - node.position, node.up) < 12.)
                    continue;
                ASSERT_FALSE(highwayReserve(roof->position, 2., slices));
                ++audit.crowns;
                break;
            }
            if (++tunnels == 32)
                break;
        }
        if (tunnels == 32)
            break;
    }
    ASSERT_EQ(audit.tiles, 384u);
    ASSERT_GT(audit.probes, 10000u);
    ASSERT_GT(audit.reserved, 10000u);
    ASSERT_GT(audit.crowns, 0u);
    std::cout << "tunnels=" << tunnels << " graded_tiles=" << audit.tiles
              << " portal_rays=" << audit.probes << " exclusion_checks=" << audit.reserved
              << " vegetated_crowns=" << audit.crowns << " grade_ms=" << audit.gradeMs << '\n';
}
} // namespace
} // namespace omg::planet
