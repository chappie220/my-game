#include "game/runtime/highway_stream.hpp"
#include <algorithm>
#include <iostream>
namespace omg::planet {
namespace {
using D = glm::dvec3;
using city::Crossing;
using Station = city::HighwayStation;
D right(const Station &n) {
  return glm::normalize(glm::cross(n.tangent, n.up));
}
} // namespace
// Survey bookmarks select real stations. No geometry is owned by the camera.
std::optional<HighwayView> highwayView(const Definition &d,
                                       const city::ContinentalNetwork &network,
                                       std::string_view site) {
  const bool bridge = site == "highway_bridge",
             inside = site == "highway_tunnel_inside",
             walk = site == "highway_surface_walk";
  if (!bridge && !inside && !walk && site != "highway_tunnel_portal")
    return {};
  double best = -1.;
  std::optional<HighwayView> view;
  city::Id route{};
  unsigned station{};
  for (auto &r : network.routes) {
    if (r.edge.road != city::Road::Highway)
      continue;
    auto &n = r.nodes;
    auto choose = [&](double score, unsigned i, D p, D look) {
      if (score <= best)
        return;
      best = score;
      view = HighwayView{p, glm::normalize(look), walk || inside};
      route = r.edge.id;
      station = i;
    };
    if (walk) {
      for (unsigned i = 5; i + 6 < n.size(); i += 17) {
        auto &a = n[i];
        if (a.distance < 5000 || r.edge.meters - a.distance < 5000 ||
            a.terrain < 90. || a.terrain > 1600.)
          continue;
        if (std::ranges::any_of(std::span(n).subspan(i - 3, 9), [](auto &b) {
              return b.incoming != Crossing::Surface;
            }))
          continue;
        double relief = 0.;
        for (auto sign : {-1., 1.})
          relief += std::abs(
              roadSample(d, glm::normalize(a.position + sign * right(a) * 170.))
                  .height -
              a.terrain);
        auto p = glm::mix(a.position, n[i + 1].position, .4) + right(a) * 3.;
        choose(1. / (1. + std::abs(relief - 30.) + std::abs(a.grade) * 20.), i,
               p, n[i + 1].position - a.position);
      }
      continue;
    }
    for (auto &s : r.structures) {
      if (n[s.first].distance < 5000. ||
          r.edge.meters - n[s.last].distance < 5000. || s.last - s.first < 3)
        continue;
      if (bridge) {
        if (s.kind == Crossing::Tunnel || s.spans < 3)
          continue;
        unsigned k = (s.first + s.last) / 2;
        auto &mid = n[k];
        double depth = glm::length(mid.position) - d.radius - mid.terrain;
        if (depth < 22. || depth > 100. || !roadSample(d, mid.up).channel())
          continue;
        auto span = std::round((mid.distance - n[s.first].distance) / s.span);
        auto pier = n[s.first].distance + span * s.span;
        D axis = mid.position + mid.tangent * (pier - mid.distance);
        D eye = axis + right(mid) * 62. - mid.tangent * 58. + mid.up * 13.;
        if (glm::length(eye) - d.radius <
            roadSample(d, glm::normalize(eye)).height + 15.)
          continue;
        choose((s.kind == Crossing::RiverBridge ? 2. : 1.) /
                   (1. + std::abs(depth - 37.)),
               k, eye, axis - eye - mid.up * 11.);
      } else if (s.kind == Crossing::Tunnel) {
        auto &start = n[s.first], &end = n[s.last];
        if (start.terrain > 1900. || start.incoming != Crossing::Surface ||
            n[s.last + 1].incoming != Crossing::Surface)
          continue;
        unsigned entry = s.last - 1;
        while (entry > s.first && end.distance - n[entry].distance < 90.)
          --entry;
        auto &a = n[entry];
        auto point = inside ? glm::mix(a.position, n[entry + 1].position, .15) +
                                  3. * right(a)
                            : start.position - 46. * start.tangent +
                                  right(start) * 6. + start.up * 4.;
        const auto outside =
            roadSample(d, glm::normalize(start.position + start.tangent * 55.));
        const double ridge =
            roadSample(d, glm::normalize(start.position + start.tangent * 210.))
                .height;
        const double score =
            1. / (1. + std::abs(s.meters - 620.) * .004 +
                  std::abs(outside.height - start.terrain - 15.) +
                  .14 * std::abs(ridge - start.terrain - 50.));
        choose(score, inside ? entry : s.first, point,
               inside ? end.position - a.position
                      : start.position + start.up * 4. - point);
      }
    }
  }
  if (!view)
    throw std::runtime_error("no matching highway alignment for bookmark");
  std::clog << "[HighwaySite] corridor=" << route << " station=" << station
            << '\n';
  return view;
}
} // namespace omg::planet
