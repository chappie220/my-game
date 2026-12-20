#include "engine/settlement/regional_stream.hpp"
#include "engine/settlement/continental_highway.hpp"
#include "engine/environment/world.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <set>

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
    const auto &world = *plan.climate->snapshot;
    auto publish = [&](unsigned region, unsigned i, const Corridor &c) {
      auto &b = buckets.at(region);
      b.corridors.push_back(i);
      b.revision = derive(derive(b.revision, c.id, c.bridges), 853, c.tunnels);
    };
    if (auto &network = plan.transport.highways) {
      for (unsigned i = 0; i < network->routes.size(); ++i) {
        auto &r = network->routes[i];
        std::set<unsigned> touched;
        for (auto &n : r.nodes)
          touched.insert(world.index(n.up));
        for (unsigned region : touched)
          publish(region, i, r.edge);
      }
    } else {
      for (unsigned i = 0; i < plan.transport.corridors.size(); ++i) {
        auto &c = plan.transport.corridors[i];
        for (unsigned side : {c.a, c.b})
          publish(side, i, c);
      }
    }
    for (unsigned i = 0; i < network.nodes.size(); ++i) {
      auto &n = network.nodes[i];
      if (n.kind == AccessKind::Settlement)
        buckets.at(world.index(n.up)).nodes.push_back(i); // even isolated hubs
    }
    // The region owning the first station imports the other endpoint.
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
      p.corridors.push_back(plan.transport.highways
                                ? plan.transport.highways->routes[i].edge
                                : plan.transport.corridors[i]);

    p.access.radius = network.radius;
    p.access.source = network.source;
    p.access.worldKey = network.worldKey;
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
    if (!p.progress.empty() &&
        p.progress.at(region).state != Progress::Complete)
      throw std::invalid_argument("unfinished regional plan");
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

namespace omg::city {
RegionalSet::RegionalSet(ResourceManager &resources,
                         std::shared_ptr<const GlobalPlan> plan)
    : root_(resources, plan), status_(plan->regions.size()) {
  for (unsigned i = 0; i < status_.size(); ++i)
    status_[i].id = plan->regions[i].id;
}
void RegionalSet::start(Entry &entry) {
  auto &target = entry.target;
  auto &r = status_[target.region];
  ++r.attempts;
  r.state = Progress::Running;
  r.error.clear();
  try {
    entry.stream->request(target.region,
                          target.local ? 0. : RegionalStream::regionalMeters,
                          target.local);
  } catch (const std::exception &e) {
    r.state = Progress::Failed;
    r.error = e.what();
  }
}
void RegionalSet::update(std::span<const Target> requested) {
  std::vector<const Target *> order;
  for (const auto &t : requested) {
    if (t.region >= status_.size())
      throw std::out_of_range("region outside plan");
    order.push_back(&t);
  }
  std::ranges::stable_sort(order, [](auto a, auto b) {
    return a->priority != b->priority ? a->priority > b->priority
                                      : a->region < b->region;
  });
  std::map<unsigned, std::string> desired;
  for (auto *t : order) {
    if (desired.size() == capacity)
      break;
    if (desired.contains(t->region))
      continue;
    try {
      desired.emplace(t->region, t->local ? t->local->key() : "regional");
    } catch (const std::invalid_argument &) {
      // start() records the validation error and retry state for this slot.
      // A corrected request always replaces this non-cacheable key.
      desired.emplace(t->region, "invalid");
    }
  }
  std::erase_if(live_, [&](const auto &pair) {
    auto it = desired.find(pair.first);
    if (it != desired.end() && it->second == pair.second.key)
      return false;
    status_[pair.first].state = Progress::Cancelled;
    return true; // destruction releases this subscriber's requests only
  });
  for (auto *t : order) {
    auto it = desired.find(t->region);
    if (it == desired.end())
      continue;
    auto &r = status_[t->region];
    r.priority = t->priority;
    if (!live_.contains(t->region)) {
      Entry e{std::unique_ptr<RegionalStream>(
                  new RegionalStream(root_, root_.index_)),
              *t, it->second};
      auto &entry = live_.emplace(t->region, std::move(e)).first->second;
      r.stage = Stage::Detail;
      r.dependencies = dependency(Stage::Settlement);
      r.attempts = r.retries = 0;
      start(entry);
    }
    desired.erase(it);
  }
}
void RegionalSet::retry(unsigned region) {
  auto &e = live_.at(region);
  if (status_[region].state != Progress::Failed)
    return;
  ++status_[region].retries;
  start(e);
}
bool RegionalSet::poll() {
  bool settled = true;
  for (auto &[i, e] : live_) {
    auto &r = status_[i];
    if (r.state == Progress::Running) {
      try {
        if (e.stream->poll())
          r.state = Progress::Complete;
      } catch (const std::exception &error) {
        r.state = Progress::Failed;
        r.error = error.what();
      }
    }
    if (r.state == Progress::Failed && !r.retries)
      retry(i);
    settled &= r.state != Progress::Running;
  }
  return settled;
}
RegionalView RegionalSet::view(unsigned i) const {
  return status_.at(i).state == Progress::Complete
             ? live_.at(i).stream->active()
             : root_.active();
}
} // namespace omg::city
