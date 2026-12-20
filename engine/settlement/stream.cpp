#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <chrono>
#include <format>
#include <set>
namespace omg::city {
std::string Request::key() const {
  Id base = config.key();
  if (!layers || (layers & ~All) || (block && (layers & Networks)) ||
      ((edits.revision || !edits.parcels.empty()) && edits.base != base))
    throw std::invalid_argument("invalid settlement request or change layer");
  auto key = std::format("city/{}/{}/{}/{}", base, layers,
                         block ? std::to_string(*block) : "*", edits.revision);
  if (config.region && config.region->farmReserve) {
    auto up = *config.region->farmReserve;
    key += std::format("/farm/{}/{}/{}", up.x, up.y, up.z);
  }
  if (planetFacades) key += "/frontage";
  if (deferPavement)
    key += "/paged";
  for (auto &[id, e] : edits.parcels)
    key += std::format("/{}/{}/{}", id, e.demolished, e.rgb);
  return key;
}
Snapshot generate(const Request &r) {
  r.key();
  using Clock = std::chrono::steady_clock;
  auto start = Clock::now();
  auto lap = [&]() {
    auto now = Clock::now();
    double ms = std::chrono::duration<double, std::milli>(now - start).count();
    start = now;
    return ms;
  };
  Snapshot s;
  auto &m = s.ms;
  const unsigned layers = r.layers;
  auto &l = s.site.layout;
  auto farms = [&] {
    auto &farm = r.config.region->farming;
    s.fields = cultivate(l, *s.grid, s.graph, s.parcels, farm, s.blocks.blocks);
    m.farms = lap();
    s.irrigation = irrigate(l, *s.grid, s.fields, farm.supply);
    m.irrigation = lap();
  };
  // Resolve the same anchor for every layer, including block-only requests.
  // Regional summaries are available directly from the plan without a survey.
  std::vector<SiteFailure> failures;
  for (;;) {
    s.site = selectSite(r.config, failures);
    m.site += lap();
    if (!s.site.chosen)
      return s;
    if (!r.config.region &&
        !(layers & (Streets | Neighborhoods | Lots | Buildings | Networks)))
      break;
    s.grid.emplace(r.config, s.site);
    Survey sample = std::cref(*s.grid);
    m.survey += lap();
    if (r.config.region && r.config.region->landscape)
      break;
    s.graph = roads(l, sample);
    m.roads += lap();
    if (!s.graph.edges.empty()) {
      if ((layers & Streets) && !r.deferPavement)
        s.pavement = pave(s.graph, sample);
      else
        pave(s.graph, sample, [](Point) { return false; });
      m.junctions += lap();
      if (!r.config.region &&
          !(layers & (Neighborhoods | Lots | Buildings | Networks)))
        break;
      s.blocks = polygonize(l, s.graph);
      m.blocks += lap();
      if (!s.blocks.blocks.empty()) {
        planNeighborhoods(l, s.graph, s.blocks, sample);
        if (r.config.region)
          s.zones =
              zoneBlocks(l, s.graph, s.blocks, sample, r.config.region->zoning);
        m.blocks += lap();
        if (r.config.region || (layers & (Lots | Buildings | Networks))) {
          s.parcels = subdivide(l, s.graph, s.blocks, sample);
          m.parcels += lap();
          if (r.config.region || (layers & (Buildings | Networks))) {
            s.buildings = construct(l, s.parcels, sample);
            m.buildings += lap();
          }
        }
        // Resolve before filtering, editing, or publishing any layer. A
        // terrain-valid road loop can still leave no viable building site.
        if (!r.config.region || !s.buildings.empty())
          break;
      }
    }
    auto reason = s.graph.edges.empty()     ? "no connected settlement road"
                  : s.blocks.blocks.empty() ? "no developable block"
                                            : "no buildable lot";
    if (!r.config.region || failures.size() >= 19)
      throw std::runtime_error(reason);
    failures.push_back({*s.site.chosen, reason});
    s.grid.reset();
    s.graph = {};
    s.pavement = {};
    s.blocks = {};
    s.zones.clear();
    s.parcels.clear();
    s.buildings.clear();
  }
  if (r.config.region && r.config.region->landscape) {
    if (r.block)
      throw std::out_of_range("unknown landscape block");
    if (layers & Lots)
      farms();
  } else if ((layers & (Neighborhoods | Lots | Buildings | Networks)) ||
             (r.config.region && (layers & Districts))) {
    Survey sample = std::cref(*s.grid);
    // Resolve the full neighbourhood before slicing the requested block.
    // Demolished neighbours must not keep a side blind.
    if (layers & (Buildings | Networks)) {
      std::erase_if(s.buildings, [&](Building &b) {
        auto it = r.edits.parcels.find(b.parcel);
        if (it == r.edits.parcels.end())
          return false;
        auto rgb = it->second.rgb;
        b.facade = glm::vec3(rgb >> 16, (rgb >> 8) & 255, rgb & 255) / 255.f;
        return it->second.demolished;
      });
      if (r.planetFacades)
        classifyFacades(s.buildings, s.graph, s.parcels);
    }
    if (r.block) {
      std::erase_if(s.zones, [&](auto &z) { return z.block != *r.block; });
      std::erase_if(s.blocks.blocks, [&](auto &b) { return b.id != *r.block; });
      std::set<Id> included;
      std::erase_if(s.parcels, [&](auto &p) {
        if (p.block != *r.block)
          return true;
        included.insert(p.id);
        return false;
      });
      std::erase_if(s.buildings,
                    [&](auto &b) { return !included.contains(b.parcel); });
      if (s.blocks.blocks.empty())
        throw std::out_of_range("unknown block");
    }
    m.blocks += lap();
    if (layers & (Lots | Buildings | Networks)) {

      if ((layers & Lots) && !r.block && r.config.region)
        farms();

      if (layers & (Buildings | Networks)) {

        if (r.config.region) {
          Id beds = 0;
          for (auto &b : s.buildings)
            if (b.use == Use::House || b.use == Use::Apartment) {
              double area = glm::length(b.footprint[1] - b.footprint[0]) *
                            glm::length(b.footprint[2] - b.footprint[1]);
              beds += std::max<Id>(1, Id(area * .72 * b.floors / 32.));
            }
          s.residents = std::min<Id>(r.config.region->residents, beds);
          s.offsite = r.config.region->residents - s.residents;
        }
        m.buildings += lap();
        if (layers & Networks) {
          s.utilities =
              infrastructure(l, s.graph, s.parcels, s.buildings, sample);
          if (!s.zones.empty())
            s.plants = commission(s.graph, s.zones, s.parcels, s.buildings,
                                  s.utilities, l.wind);
          m.utilities = lap();
        }
      }
    }
  }
  std::set<Id> seen{l.id};
  auto check = [&](const auto &list) {
    for (auto &x : list)
      if (!seen.insert(x.id).second)
        throw std::runtime_error("settlement ID collision");
  };
  check(l.districts);
  check(s.graph.nodes);
  check(s.graph.edges);
  check(s.graph.intersections);
  check(s.blocks.blocks);
  check(s.zones);
  check(s.parcels);
  check(s.fields);
  check(s.irrigation.nodes);
  check(s.irrigation.links);
  check(s.buildings);
  check(s.plants);
  for (auto &net : s.utilities.networks) {
    check(net.nodes);
    check(net.links);
  }
  check(s.utilities.services);
  check(s.utilities.underground);
  if (!(layers & Districts))
    l.districts.clear();
  if (layers & (Neighborhoods | Lots))
    for (const auto &e : s.graph.edges)
      s.roadIds.push_back(e.id);
  if (!(layers & Streets)) {
    s.grid.reset();
    s.graph = {};
  }
  if (!(layers & (Neighborhoods | Districts)))
    s.zones.clear();
  if (!(layers & Neighborhoods))
    s.blocks = {};
  if (!(layers & Lots))
    s.parcels = {};
  if (!(layers & Buildings))
    s.buildings = {};
  return s;
}
void Stream::cancel() {
  if (pending_) {
    resources_.cancelIfExclusive(*pending_);
    resources_.release(*pending_);
    pending_.reset();
  }
}
void Stream::request(Request r) {
  auto key = r.key();
  if (pending_ && key == key_)
    return;
  cancel();
  key_ = std::move(key);
  for (auto &item : cache_)
    if (item.key == key_) {
      active_ = item.data;
      return;
    }
  pending_ = resources_.request<Snapshot>(
      ResourceType::mesh, key_, [r = std::move(r)] { return generate(r); });
}
bool Stream::poll() {
  if (!pending_)
    return true;
  if (resources_.state(*pending_) == ResourceState::loading)
    return false;
  try {
    resources_.wait(*pending_);
    auto candidate = resources_.get(*pending_);
    if (!candidate || !candidate->site.chosen)
      throw std::runtime_error("no viable settlement site");
    cache_.push_back({key_, candidate});
    if (cache_.size() > 3)
      cache_.pop_front();
    active_ = candidate;
  } catch (...) {
    cancel();
    throw;
  }
  cancel();
  return true;
}
Lease Stream::wait() {
  if (pending_) {
    try {
      resources_.wait(*pending_);
    } catch (...) {
      cancel();
      throw;
    }
    poll();
  }
  return active_;
}
} // namespace omg::city
