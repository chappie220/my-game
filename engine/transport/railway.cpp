#include "engine/transport/railway.hpp"
#include "engine/industry/supply_chain.hpp"
namespace omg::transport {
using economy::Good;
bool Railway::unload(industry::SupplyChain &c, Id id) {
  if (!id || id > manifest)
    throw std::logic_error("unknown F1 waybill");
  if (id <= received)
    return false;
  auto &ore = c.stock[unsigned(Good::Ore)];
  ore.inTransit -= load;
  ore.available += load;
  delivered += load;
  load = 0;
  received = id;
  return true;
}
void Railway::advance(industry::SupplyChain &c, const Line &l, bool blocked) {
  if (blocked)
    return;
  auto t = service(l, tick);
  if (t.until == l.edges[t.leg].ticks + dwellTicks) {
    if (!t.leg && c.mineOpen) {
      auto &o = c.stock[unsigned(Good::Ore)];
      auto n = std::min<Id>(l.capacity,
                            economy::commodity(Good::Ore).storage - o.held());
      if (n) {
        if (manifest == UINT64_MAX)
          throw std::overflow_error("rail sequence");
        ++manifest;
        load = unsigned(n);
        o.imported += load;
        o.inTransit += load;
      }
    } else if (t.leg && load)
      unload(c, manifest);
  }
  ++tick;
}
Frame freightPose(double x) {
  // Elevated stockpile spur clears the field access road. The grade eases onto
  // the reception track.
  auto position = [](double u) {
    return V(u, -3.5 - 26.5 * glm::smoothstep(0., 178., u),
             .62 + 5.58 * (1 - glm::smoothstep(0., 285., u)));
  };
  auto t = normalize(position(x + .01) - position(x - .01)),
       n = normalize(cross(V(0, 0, 1), t));
  return {position(x), {t, n, cross(t, n)}};
}
} // namespace omg::transport
