#include "engine/settlement/regional_stream.hpp"
#include "engine/environment/world.hpp"
#include <cmath>
#include <format>
#include <map>

namespace omg::city {
struct RegionalStream::Index {
  struct Bucket {
    std::vector<unsigned> places, corridors, nodes, links;
    Id revision{};
    std::optional<Id> center;
  };
  AccessNetwork network;
  std::vector<Bucket> buckets;

  explicit Index(const GlobalPlan &plan)
      : network(buildAccess(plan)), buckets(plan.regions.size()) {
    for (auto &c : plan.centers)
      buckets.at(c.region).center = c.id;
    for (unsigned i = 0; i < plan.places.size(); ++i)
      buckets.at(plan.places[i].region).places.push_back(i);
    for (unsigned i = 0; i < plan.transport.corridors.size(); ++i) {
      auto &c = plan.transport.corridors[i];
      for (unsigned side : {c.a, c.b}) {
        auto &b = buckets.at(side);
        b.corridors.push_back(i);
        // Optional alignment surveys refine counts under the same plan ID.
        b.revision =
            derive(derive(b.revision, c.id, c.bridges), 853, c.tunnels);
      }
    }
    const auto &world = *plan.climate->snapshot;
    for (unsigned i = 0; i < network.nodes.size(); ++i) {
      auto &n = network.nodes[i];
      if (n.kind == AccessKind::Settlement)
        buckets.at(world.index(n.up)).nodes.push_back(i); // even isolated hubs
    }
    // buildAccess emits links from the interior toward each portal. The two
    // sides own disjoint links and each imports the same canonical portal.
    for (unsigned i = 0; i < network.links.size(); ++i) {
      auto &a = network.nodes.at(network.links[i].a);
      buckets.at(world.index(a.up)).links.push_back(i);
    }
  }
  RegionalPage load(const GlobalPlan &plan, unsigned region) const {
    RegionalPage p;
    p.region = region;
    p.profile = plan.regions.at(region);
    p.policy = plan.policies.at(region);
    p.land = plan.land.at(region);
    p.agriculture = plan.agriculture.at(region);
    auto &b = buckets.at(region);
    for (auto i : b.places)
      p.places.push_back(plan.places[i]);
    for (auto i : b.corridors)
      p.corridors.push_back(plan.transport.corridors[i]);

    p.access.radius = network.radius;
    std::map<unsigned, unsigned> offsets;
    auto add = [&](unsigned index) {
      auto [entry, inserted] =
          offsets.try_emplace(index, unsigned(offsets.size()));
      if (inserted)
        p.access.nodes.push_back(network.nodes.at(index));
      return entry->second;
    };
    for (auto i : b.nodes)
      add(i);
    for (auto i : b.links) {
      auto e = network.links[i];
      e.a = add(e.a);
      e.b = add(e.b);
      p.access.links.push_back(e);
    }
    return p;
  }
};

RegionalStream::RegionalStream(ResourceManager &catalog,
                               std::shared_ptr<const GlobalPlan> plan)
    : resources_(catalog), local_(catalog), active_{std::move(plan), {}, {}} {
  if (!active_.plan || !active_.plan->climate)
    throw std::invalid_argument("missing regional plan");
  index_ = std::make_shared<const Index>(*active_.plan);
}

const AccessNetwork &RegionalStream::network() const { return index_->network; }

void RegionalStream::cancel() {
  local_.cancel();
  if (pending_) {
    resources_.cancelIfExclusive(*pending_);
    resources_.release(*pending_);
    pending_.reset();
  }
  staged_.reset();
  key_.clear();
  near_ = false;
}

void RegionalStream::request(unsigned region, double meters,
                             std::optional<Request> r) {
  const auto &p = *active_.plan;
  const auto &b = index_->buckets.at(region);
  if (!(meters >= 0. && std::isfinite(meters)))
    throw std::invalid_argument("invalid target distance");
  if (meters > regionalMeters) {
    cancel();
    active_ = {active_.plan, {}, {}};
    return;
  }
  bool near = meters <= localMeters;
  auto pageKey = std::format("region/{}/{}/{}", p.id, region, b.revision);
  auto key = pageKey;
  if (near) {
    if (!r)
      r.emplace().config = b.center ? p.local(*b.center) : p.landscape(region);
    auto &c = r->config;
    if (!c.region || c.region->plan != p.id ||
        p.climate->snapshot->index(c.anchor) != region ||
        c.world.key() != p.config.world.key())
      throw std::invalid_argument(
          "local survey outside requested plan or region");
    key += "/" + r->key();
  }
  if (key == key_)
    return;
  cancel();
  try {
    key_ = std::move(key);
    near_ = near;
    for (auto &item : cache_)
      if (item->region == region)
        staged_ = item;
    if (!staged_)
      pending_ = resources_.request<RegionalPage>(
          ResourceType::mesh, std::move(pageKey),
          [index = index_, plan = active_.plan, region] {
            return index->load(*plan, region);
          });
    if (near_)
      local_.request(std::move(*r));
  } catch (...) {
    cancel();
    throw;
  }
}

bool RegionalStream::poll() {
  if (key_.empty())
    return true;
  try {
    if (pending_) {
      if (resources_.state(*pending_) == ResourceState::loading)
        return false;
      resources_.wait(*pending_);
      staged_ = resources_.get(*pending_);
      if (!staged_)
        throw std::runtime_error("missing regional publication");
      cache_.push_back(staged_);
      if (cache_.size() > capacity)
        cache_.pop_front();
      resources_.release(*pending_);
      pending_.reset();
    }
    if (near_ && !local_.poll())
      return false;
    active_ = {active_.plan, std::move(staged_),
               near_ ? local_.active() : Lease{}};
    key_.clear();
    near_ = false;
    return true;
  } catch (...) {
    cancel();
    throw;
  }
}
RegionalView RegionalStream::wait() {
  try {
    if (pending_)
      resources_.wait(*pending_);
    if (near_)
      local_.wait();
    poll();
    return active_;
  } catch (...) {
    cancel();
    throw;
  }
}
} // namespace omg::city
