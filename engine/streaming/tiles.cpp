#include "engine/streaming/tiles.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg::planet {
TileStream::TileStream(ResourceManager &catalog, Definition definition,
                       unsigned uploads, unsigned parallel, unsigned cache,
                       Generator generator, std::string variant)
    : catalog_(catalog), definition_(definition), uploadLimit_(uploads),
      parallel_(parallel), capacity_(cache), generate_(std::move(generator)), variant_(std::move(variant)) {
  definition_.validate();
  if (!uploadLimit_ || !parallel_ || !capacity_ || !generate_)
    throw std::invalid_argument("invalid streaming limits");
}

TileStream::~TileStream() {
  for (auto &[key, entry] : entries_)
    cancel(entry);
}

void TileStream::replaceGenerator(Generator generator, std::string variant) {
  // Keep the submitted leases visible until a complete resurvey is uploaded.
  for (auto &[key, entry] : entries_)
    cancel(entry);
  entries_.clear();
  order_.clear();
  uploads_.clear();
  prepared_ = pending_ = superseded_ = false;
  generate_ = std::move(generator);
  variant_ = std::move(variant);
}

void TileStream::cancel(Entry &entry) {
  if (entry.job) {
    catalog_.cancelIfExclusive(*entry.job);
    catalog_.release(*entry.job);
    entry.job.reset();
    ++stats_.cancelled;
  }
}

void TileStream::begin(const std::map<Patch, double> &target) {
  std::size_t pinned = target.size();
  for (const auto &lease : active_)
    pinned += !target.contains(lease->patch);
  if (pinned > capacity_)
    throw std::length_error(
        "terrain cover and active leases exceed cache capacity");

  // Allocate bookkeeping before dropping any candidate. No stale completion
  // can be published through a recycled ResourceManager handle.
  std::vector<Patch> order;
  order.reserve(target.size());
  std::map<Patch, Entry> missing;
  for (const auto &[key, value] : target) {
    order.push_back(key);
    if (!entries_.contains(key))
      missing.try_emplace(key);
  }
  std::vector<decltype(entries_)::iterator> cold;
  cold.reserve(entries_.size());
  for (auto it = entries_.begin(); it != entries_.end(); ++it) {
    if (!it->second.active && !target.contains(it->first))
      cold.push_back(it);
  }
  std::ranges::sort(cold, {}, [](auto it) { return it->second.lastUse; });
  for (auto it : cold) {
    cancel(it->second);
    if (!it->second.data || entries_.size() + missing.size() > capacity_) {
      stats_.evicted += bool(it->second.data);
      entries_.erase(it);
    }
  }
  entries_.merge(missing);
  for (auto &[key, entry] : entries_) {
    entry.wanted = target.contains(key);
    if (!entry.wanted) {
      entry.uploaded = entry.active;
      continue;
    }
    entry.priority = target.at(key);
    entry.lastUse = stats_.epoch + 1;
    ++stats_.requested;
    stats_.hits += bool(entry.data);
  }
  order_.swap(order);
  started_ = Clock::now();
  pending_ = true;
}

void TileStream::update(std::span<const Request> requests, bool teleport) {
  std::map<Patch, double> desired;
  for (const auto &r : requests) {
    r.patch.tile.validate();
    if (r.patch.stitch > 15 || !std::isfinite(r.priority))
      throw std::invalid_argument("invalid terrain request");
    auto [it, inserted] = desired.emplace(r.patch, r.priority);
    if (!inserted)
      it->second = std::max(it->second, r.priority);
  }
  for (auto it = desired.begin(); it != desired.end(); ++it)
    if (it != desired.begin() && std::prev(it)->first.tile == it->first.tile)
      throw std::invalid_argument("conflicting terrain stitch masks");
  // Freeze an in-flight cover until it is complete. Ordinary movement can
  // reprioritize shared tiles without starving the remaining edge patches.
  prepared_ = false;
  const bool changed = desired.size() != order_.size() ||
                       std::ranges::any_of(order_, [&](Patch p) {
                         return !desired.contains(p);
                       });
  const bool returned = changed && pending_ &&
                        desired.size() == active_.size() &&
                        std::ranges::all_of(active_, [&](const Lease &tile) {
                          return desired.contains(tile->patch);
                        });
  superseded_ = changed && pending_ && !teleport && !returned;
  if (changed && !superseded_)
    begin(desired);
  for (const auto &r : requests) {
    auto it = entries_.find(r.patch);
    if (it != entries_.end() && it->second.wanted) {
      it->second.error = r.error;
      it->second.priority = desired.at(r.patch);
    }
  }
  uploads_.clear();
  if (!pending_)
    return;

  unsigned inFlight = 0;
  for (auto key : order_) {
    auto &entry = entries_.at(key);
    if (auto it = desired.find(key); it != desired.end())
      entry.priority = it->second;
    entry.offered = false;
    if (!entry.job)
      continue;
    const auto handle = *entry.job;
    const auto state = catalog_.state(handle);
    if (state == ResourceState::loading) {
      ++inFlight;
      continue;
    }
    auto data = catalog_.get(handle);
    std::exception_ptr failure;
    if (!data || data->patch != key) {
      try {
        catalog_.wait(handle);
        throw std::runtime_error("invalid terrain publication");
      } catch (...) {
        failure = std::current_exception();
      }
    }
    catalog_.release(handle);
    entry.job.reset();
    if (failure) {
      ++stats_.failures;
      if (++entry.attempts >= 3) {
        entry.attempts = 0;
        std::rethrow_exception(failure);
      }
      continue;
    }
    entry.attempts = 0;
    ++stats_.generated;
    stats_.generationMs += data->generationMs;
    stats_.meshMs += data->meshMs;
    stats_.collisionMs += data->collisionMs;
    entry.data = std::move(data);
  }
  std::ranges::sort(order_, [&](Patch a, Patch b) {
    const auto x = entries_.at(a).priority, y = entries_.at(b).priority;
    return x != y ? x > y : a < b;
  });
  unsigned offered = 0;
  for (auto key : order_) {
    auto &entry = entries_.at(key);
    if (!entry.data) {
      if (!entry.job && inFlight < parallel_) {
        const auto name = "terrain/" + variant_ + definition_.key() + "/" +
                          std::string(dit::effort_names[std::size_t(definition_.effort)]) + "/" +
                          key.tile.key() + "/" + std::to_string(key.stitch);
        entry.job = catalog_.request<Terrain>(
            ResourceType::mesh, name,
            [fn = generate_, def = definition_, key] { return fn(def, key); });
        ++inFlight;
      }
    } else if (!entry.active) {
      if (!entry.uploaded && offered < uploadLimit_) {
        entry.offered = true;
        ++offered;
      }
      if (entry.offered || entry.uploaded)
        uploads_.push_back(entry.data);
    }
  }
  prepared_ = true;
  report();
}

bool TileStream::submitted() {
  if (!prepared_)
    return false;
  prepared_ = false;
  bool complete = true;
  for (auto key : order_) {
    auto &entry = entries_.at(key);
    if (entry.offered)
      entry.uploaded = true;
    complete &= entry.uploaded;
  }
  if (!complete)
    return false;
  std::vector<Lease> next;
  next.reserve(order_.size());
  for (auto &[key, entry] : entries_) {
    entry.uploaded = entry.active = entry.wanted;
    if (entry.active)
      next.push_back(entry.data);
    entry.offered = false;
  }
  active_.swap(next);
  uploads_.clear();
  pending_ = false;
  ++stats_.epoch;
  stats_.latencyMs =
      std::chrono::duration<double, std::milli>(Clock::now() - started_)
          .count();
  report();
  return true;
}

void TileStream::report() {
  stats_.cacheBytes = stats_.cached = stats_.generating = stats_.ready =
      stats_.uploading = 0;
  for (const auto &[key, entry] : entries_) {
    stats_.generating += entry.job.has_value();
    if (auto *data = entry.data.get()) {
      ++stats_.cached;
      stats_.cacheBytes +=
          sizeof(Terrain) + data->mesh.vertices.capacity() * sizeof(Vertex) +
          data->mesh.indices.capacity() * sizeof(std::uint32_t) +
          data->mesh.subsets.capacity() * sizeof(Subset) +
          data->collision.capacity() * sizeof(glm::dvec3);
      if (!entry.active && entry.wanted) {
        if (entry.offered || entry.uploaded)
          ++stats_.uploading;
        else
          ++stats_.ready;
      }
    }
  }
}

const char *TileStream::state(Patch key) const {
  auto it = entries_.find(key);
  if (it == entries_.end())
    return "Unloaded";
  auto &entry = it->second;
  if (entry.active)
    return entry.wanted ? "Resident" : "Evicting";
  if (entry.job)
    return "Generating";
  if (entry.wanted && (entry.uploaded || entry.offered))
    return "GPU Uploading";
  return entry.data ? "CPU Ready" : "Requested";
}

double TileStream::priority(Patch key) const {
  auto it = entries_.find(key);
  return it == entries_.end() ? 0. : it->second.priority;
}
} // namespace omg::planet
