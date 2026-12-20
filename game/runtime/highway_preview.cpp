#include "game/runtime/highway_preview.hpp"
#include <algorithm>

namespace omg::city {
using D = glm::dvec3;
std::shared_ptr<const Mesh> highwayPreview(const ContinentalNetwork &network,
                                           const planet::Definition &world,
                                           const planet::Tangent &frame) {
  auto mesh = std::make_shared<Mesh>();
  for (auto key : network.query(frame.origin, 26000.)) {
    auto stations = network.stations(key);
    for (unsigned j = 1; j < stations.size(); ++j) {
      const auto &a = stations[j - 1], &b = stations[j];
      const bool tunnel = b.incoming == Crossing::Tunnel;
      const glm::vec3 color = tunnel ? glm::vec3(.97, .20, .095)
                              : b.incoming == Crossing::Surface
                                  ? glm::vec3(.99, .70, .15)
                                  : glm::vec3(.02, .87, 1.);
      const unsigned cuts =
          unsigned(std::ceil(glm::distance(a.position, b.position) / 18.));
      for (unsigned i = 0; i <= cuts; ++i) {
        auto u = double(i) / cuts;
        auto center = glm::mix(a.position, b.position, u);
        auto up = glm::normalize(center);
        auto side =
            glm::normalize(glm::cross(up, glm::mix(a.tangent, b.tangent, u)));
        auto half = std::lerp(a.halfWidth, b.halfWidth, u) * 1.75;
        center =
            up *
            (std::max(glm::length(center),
                      world.radius + planet::roadSample(world, up).height) +
             20.);
        auto k = unsigned(mesh->vertices.size());
        for (double s : {-half, half})
          mesh->vertices.push_back(
              {glm::vec3(frame.local(center + s * side)),
               glm::vec3(glm::transpose(frame.axes) * up),
               color,
               {0, .86f},
               {},
               glm::vec4(glm::transpose(frame.axes) * side, 1)});
        if (i && !(tunnel && i % 4 == 0))
          mesh->indices.insert(mesh->indices.end(),
                               {k - 2, k, k + 1, k - 2, k + 1, k - 1});
      }
    }
  }
  if (mesh->indices.empty())
    return {};
  mesh->finalize();
  return mesh;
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
