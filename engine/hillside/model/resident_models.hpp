#pragma once

#include "dit.hpp"
#include "../housing_plan.hpp"

#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>

namespace omg::dit {
// Configuration is lexical; runtime workers set their own scope explicitly.
class EffortScope {
    static inline thread_local Effort current_ = Effort::High;
    Effort previous_;
public:
    explicit EffortScope(Effort effort) noexcept : previous_(std::exchange(current_, effort)) {}
    ~EffortScope() { current_ = previous_; }
    EffortScope(const EffortScope &) = delete;
    EffortScope &operator=(const EffortScope &) = delete;
    static Effort current() noexcept { return current_; }
};

struct ResidentNetwork {
    Model model;
    Arena arena;
    std::optional<home::House> floorProjection;

    explicit ResidentNetwork(const std::filesystem::path &path)
        : model(Model::load(path)), arena(model, EffortScope::current()) {
        if (profile(EffortScope::current()).heun && model.conditions()==16 && model.categories()==9) {
            floorProjection.emplace();
            for (auto &floor : floorProjection->floor) {
                floor.rooms.reserve(9);
                floor.doors.reserve(9);
            }
        }
    }

    template<std::size_t N>
    void sample(Condition condition, std::uint64_t seed, std::array<float,N> &out, CandidateScorer scorer = {}) {
        model.sample_effort(arena, condition, seed, out, EffortScope::current(), scorer);
    }
};

// The owner outlives all generation jobs (not the other way around).
// No file is read and no Arena is allocated until the first activation.
class ResidentModels {
    friend class ModelScope;
    friend class NetworkLease;
    mutable std::recursive_mutex mutex_;
    std::map<std::pair<std::filesystem::path,bool>,ResidentNetwork> networks_;
    std::size_t bytes_{};
    std::size_t requests_{};

    ResidentNetwork &load(const std::filesystem::path &p) {
        const auto key=std::filesystem::weakly_canonical(p);
        auto [it,created]=networks_.try_emplace(std::pair{key, profile(EffortScope::current()).heun},key);
        if(created) bytes_+=it->second.arena.bytes();
        ++requests_;
        return it->second;
    }

public:
    struct Metrics { std::size_t models{}, scratchBytes{}, requests{}; };
    Metrics metrics() const {
        const std::lock_guard lock(mutex_);
        return {networks_.size(),bytes_,requests_};
    }
};

// One scoped generation at a time uses the shared arenas. Nested calls such
// as MixedUse -> Shop use the same scope and reuse the commercial network.
class ModelScope {
    friend class NetworkLease;
    static inline thread_local ResidentModels *current_{};
    std::unique_lock<std::recursive_mutex> lock_;
    ResidentModels *previous_;

    static std::recursive_mutex &mutexFor(ResidentModels &cache) {
        if(current_ && current_!=&cache)
            throw std::logic_error("cannot nest generation scopes for different model caches");
        return cache.mutex_;
    }

public:
    explicit ModelScope(ResidentModels &cache)
        : lock_(mutexFor(cache)), previous_(std::exchange(current_,&cache)) {}
    ~ModelScope() { current_=previous_; }
    ModelScope(const ModelScope &)=delete;
    ModelScope &operator=(const ModelScope &)=delete;
};

// Lifetime is restricted to a generation function/Builder; Scene stores
// neither leases nor a pointer to the cache. Non-street callers retain the
// original isolated scratch behavior.
class NetworkLease {
    std::optional<ResidentNetwork> local_;
    ResidentNetwork *network_;

public:
    explicit NetworkLease(const std::filesystem::path &p)
        : network_(ModelScope::current_ ? &ModelScope::current_->load(p) :
                                        &local_.emplace(p)) {}
    NetworkLease(const NetworkLease &)=delete;
    NetworkLease &operator=(const NetworkLease &)=delete;

    ResidentNetwork &get() { return *network_; }

    template<std::size_t N>
    void sample(Condition condition,std::uint64_t seed,std::array<float,N> &out, CandidateScorer scorer = {}) {
        get().sample(condition, seed, out, scorer);
    }
};
} // namespace omg::dit
