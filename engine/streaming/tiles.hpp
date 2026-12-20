#pragma once

#include "engine/planet/types.hpp"
#include "engine/resources/resource_manager.hpp"
#include <chrono>
#include <functional>
#include <map>
#include <span>

namespace omg::planet {
struct StreamStats {
    std::size_t cacheBytes{}, cached{}, generating{}, ready{}, uploading{};
    std::size_t requested{}, hits{}, generated{}, cancelled{}, failures{}, evicted{};
    double generationMs{}, meshMs{}, collisionMs{}, latencyMs{};
    std::uint64_t epoch{};
};

// All methods run on the resource owner thread. The catalog outlives the stream.
// Each request set is a complete, balanced terrain cover supplied by select().
class TileStream {
  public:
    using Generator = std::function<Terrain(const Definition &, Patch)>;
    TileStream(ResourceManager &, Definition, unsigned uploads = 16, unsigned parallel = 32,
               unsigned cache = 1024, Generator = generate, std::string variant = {});
    ~TileStream();
    TileStream(const TileStream &) = delete;
    TileStream &operator=(const TileStream &) = delete;

    void replaceGenerator(Generator, std::string variant);
    void update(std::span<const Request> requests, bool teleport = false);
    // Keep both lists GPU-resident. Only active() may be drawn or used for physics.
    const std::vector<Lease> &active() const { return active_; }
    const std::vector<Lease> &uploads() const { return uploads_; }
    // Acknowledge the latest update only after successful RHI submission.
    bool submitted();
    bool settled() const { return !pending_ && !superseded_; }
    const Definition &definition() const { return definition_; }
    const StreamStats &stats() const { return stats_; }
    const char *state(Patch) const;
    double priority(Patch) const;
    double error(Patch key) const { return entries_.at(key).error; }

  private:
    using Clock = std::chrono::steady_clock;
    struct Entry {
        Lease data;
        std::optional<ResourceHandle<Terrain>> job;
        std::uint64_t lastUse{};
        unsigned attempts{};
        double priority{}, error{};
        bool active{}, wanted{}, uploaded{}, offered{};
    };
    void begin(const std::map<Patch, double> &);
    void cancel(Entry &);
    void report();

    ResourceManager &catalog_;
    Definition definition_;
    unsigned uploadLimit_, parallel_, capacity_;
    Generator generate_;
    std::string variant_;
    StreamStats stats_;
    std::map<Patch, Entry> entries_;
    std::vector<Lease> active_, uploads_;
    std::vector<Patch> order_;
    Clock::time_point started_;
    bool pending_{}, superseded_{}, prepared_{};
};
} // namespace omg::planet
