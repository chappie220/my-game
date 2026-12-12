#include "engine/settlement/scenarios.hpp"
#include "engine/settlement/traversal.hpp"
#include <algorithm>
namespace omg::city {
Config localStudy(const Study &s, GlobalPlan &p) {
  if (s.key == "pass" || s.key == "crossing") {
    auto sites = refineTransport(p, 64);
    auto expected = s.key == "pass" ? Crossing::Tunnel : Crossing::RiverBridge;
    for (auto &x : sites)
      if (x.region == s.region &&
          std::ranges::contains(x.path.structures, expected, &Structure::kind))
        return section(p, x);
    throw std::runtime_error("study route is no longer feasible");
  }
  auto c = std::ranges::find(p.centers, s.region, &Center::region);
  if (c == p.centers.end())
    return p.landscape(s.region);
  return p.local(c->id);
}
} // namespace omg::city
