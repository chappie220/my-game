#pragma once
#include "engine/settlement/access.hpp"
#include "engine/settlement/stream.hpp"

namespace omg::city {
enum class Detail { Global, Regional, Local };

struct RegionalPage {
  unsigned region{};
  RegionProfile profile;
  Policy policy;
  LandUse land;
  Agronomy agriculture;
  std::vector<Place> places;
  std::vector<Corridor> corridors; // pre-population region reservations
  std::vector<unsigned> highwayRoutes; // plan.transport.highways->routes indices
  AccessNetwork access; // local dense offsets, shared node and corridor IDs
};

struct RegionalView {
  std::shared_ptr<const GlobalPlan> plan;
  std::shared_ptr<const RegionalPage> page;
  Lease local;
  Detail detail() const {
    return local ? Detail::Local : page ? Detail::Regional : Detail::Global;
  }
};

// Owner thread only. The catalog must outlive the stream. Published views
// retain the plan, regional page and optional settlement independently.
class RegionalStream {
public:
  static constexpr double localMeters = 3000., regionalMeters = 250000.;
  static constexpr unsigned capacity = 4;
  RegionalStream(ResourceManager &, std::shared_ptr<const GlobalPlan>);
  ~RegionalStream() { cancel(); }
  RegionalStream(const RegionalStream &) = delete;
  // Distance is measured to the target, not to the center of the planet.
  // The default near target is the regional center or an empty landscape.
  void request(unsigned region, double meters, std::optional<Request> = {});
  bool poll();
  RegionalView wait();
  RegionalView active() const { return active_; }
  void cancel();
  const AccessNetwork &network() const;

private:
  friend class RegionalSet;
  struct Index;
  explicit RegionalStream(const RegionalStream &owner,
                          std::shared_ptr<const Index> index)
      : resources_(owner.resources_), index_(std::move(index)),
        local_(resources_), active_{owner.active_.plan, {}, {}} {}
  ResourceManager &resources_;
  std::shared_ptr<const Index> index_;
  Stream local_;
  RegionalView active_;
  std::deque<std::shared_ptr<const RegionalPage>> cache_;
  std::optional<ResourceHandle<RegionalPage>> pending_;
  std::shared_ptr<const RegionalPage> staged_;
  std::string key_;
  bool near_{};
};
struct Target {
  unsigned region{};
  int priority{};
  std::optional<Request> local; // absent for a cheap regional page
};

// One immutable global network, independent pending handles per live region.
// The owner supplies its complete desired set, highest priority wins per cell.
class RegionalSet {
public:
  static constexpr unsigned capacity = 5;
  RegionalSet(ResourceManager &, std::shared_ptr<const GlobalPlan>);
  void update(std::span<const Target>);
  bool poll();
  void retry(unsigned region);
  RegionalView view(unsigned region) const;
  const auto &status() const { return status_; }
  const AccessNetwork &network() const { return root_.network(); }
  size_t size() const { return live_.size(); }

private:
  struct Entry {
    std::unique_ptr<RegionalStream> stream;
    Target target;
    std::string key;
  };
  void start(Entry &);
  RegionalStream root_;
  std::map<unsigned, Entry> live_;
  std::vector<RegionProgress> status_;
};
} // namespace omg::city
