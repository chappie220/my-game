#include "game/runtime/highway_preview.hpp"
#include <algorithm>
#include <cmath>

namespace omg::city {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
struct Ribbons {
  const planet::Definition &world;
  const planet::Tangent &frame;
  RoadLens lens;
  Mesh mesh;

  // A diagnostic stroke follows the ground above the bore. In the street
  // pass the same bore is hidden and its approach terminates at the portal.
  void segment(const HighwayStation &a, const HighwayStation &b) {
    const bool diagram = lens == RoadLens::Engineering;
    const bool tunnel = b.incoming == Crossing::Tunnel;
    if (!diagram && tunnel)
      return;
    const bool bridge = !tunnel && b.incoming != Crossing::Surface;
    const double length = glm::distance(a.position, b.position);
    unsigned cuts = unsigned(std::ceil(length / (diagram ? 18. : 9.)));
    auto tint = diagram  ? (tunnel   ? V(.97, .20, .095)
                            : bridge ? V(.02, .87, 1.)
                                     : V(.99, .70, .15))
                : bridge ? V(.22, .24, .25)
                         : V(.085, .095, .106);
    for (unsigned i = 0; i <= cuts; ++i) {
      double u = double(i) / cuts;
      auto t = glm::mix(a.tangent, b.tangent, u);
      auto center = glm::mix(a.position, b.position, u);
      auto up = glm::normalize(center);
      auto side = glm::normalize(glm::cross(up, t));
      double half = std::lerp(a.halfWidth, b.halfWidth, u);
      if (diagram) {
        const double ground = planet::roadSample(world, up).height;
        center =
            up * (std::max(glm::length(center), world.radius + ground) + 20.);
        half *= 1.75;
      }
      auto base = unsigned(mesh.vertices.size());
      constexpr double crossSection[]{-1.,  -.942, -.94, -.017, -.015,
                                      .015, .017,  .94,  .942,  1.};
      for (double x : crossSection) {
        auto v = center + side * (half * x);
        if (!diagram)
          v += up * .055;
        V n = glm::transpose(frame.axes) * up;
        V right = glm::transpose(frame.axes) * side;
        const bool stripe = std::abs(x) >= .942 || std::abs(x) <= .015;
        V color = diagram ? tint : stripe ? V(.71, .67, .51) : tint;
        mesh.vertices.push_back(
            {V(frame.local(v)), n, color, {0, .86f}, {}, glm::vec4(right, 1)});
      }
      if (!i || (diagram && tunnel && i % 4 == 0))
        continue;
      // Keep lane stripes and shoulders in the same batch as the pavement.
      for (unsigned j = 0; j + 1 < std::size(crossSection); ++j) {
        auto k = base + j;
        mesh.indices.insert(mesh.indices.end(),
                            {k - 10, k, k + 1, k - 10, k + 1, k - 9});
      }
    }
  }
};
} // namespace

std::shared_ptr<const Mesh>
highwayPreview(const ContinentalNetwork &network,
               const planet::Definition &world, const planet::Tangent &frame,
               RoadLens lens,
               std::span<const settlement::walkable::HighwayPortal> portals) {
  Ribbons ribbons{world, frame, lens, {}};
  const auto range = lens == RoadLens::District ? 7000. : 26000.;
  for (auto key : network.query(frame.origin, range)) {
    auto &p = network.pages[key];
    auto &r = network.routes[p.route];
    unsigned first = p.first, last = p.last;
    for (auto &link : portals)
      if (link.corridor == r.edge.id) {
        if (link.fromStart)
          first = std::max(first, link.join);
        else
          last = std::min(last, link.join);
      }
    for (unsigned i = first + 1; i <= last; ++i)
      ribbons.segment(r.nodes[i - 1], r.nodes[i]);
  }
  for (auto &link : portals)
    for (size_t i = 1; i < link.ramp.size(); ++i)
      ribbons.segment(link.ramp[i - 1], link.ramp[i]);
  if (ribbons.mesh.indices.empty())
    return {};
  ribbons.mesh.finalize();
  return std::make_shared<const Mesh>(std::move(ribbons.mesh));
}

D structureFocus(const ContinentalNetwork &network) {
  double best = 0.;
  std::optional<D> focus;
  for (auto &r : network.routes) {
    if (r.edge.road != Road::Highway)
      continue;
    for (size_t k = 1; k < r.structures.size(); ++k) {
      auto &a = r.structures[k - 1], &b = r.structures[k];
      if ((a.kind == Crossing::Tunnel) == (b.kind == Crossing::Tunnel))
        continue;
      auto &left = r.nodes[a.first], &right = r.nodes[b.last];
      double span = right.distance - left.distance;
      if (span > 3100. || a.meters < 200 || b.meters < 200 ||
          left.distance < 15000. || r.edge.meters - right.distance < 15000.)
        continue;
      double score =
          std::min(a.meters, b.meters) *
          (a.kind == Crossing::RiverBridge || b.kind == Crossing::RiverBridge
               ? 3
               : 1);
      if (score > best) {
        best = score;
        focus = glm::normalize(left.up + right.up);
      }
    }
  }
  if (!focus)
    throw std::runtime_error("no adjacent bridge and tunnel on this planet");
  return *focus;
}
} // namespace omg::city
