#pragma once
#include "engine/resources/resource_manager.hpp"
#include "engine/settlement/edits.hpp"
#include "engine/settlement/fields.hpp"
#include "engine/settlement/industry.hpp"
#include "engine/settlement/irrigation.hpp"
#include "engine/settlement/utilities.hpp"
#include "engine/settlement/zoning.hpp"
#include <deque>
namespace omg::city {
enum Layer : unsigned {
  Settlement = 1,
  Districts = 2,
  Streets = 4,
  Neighborhoods = 8,
  Lots = 16,
  Buildings = 32,
  Networks = 64,
  All = 127
};
struct Request {
  Config config;
  unsigned layers{All};
  std::optional<Id> block;
  Changes edits;
  bool deferPavement{};
  bool planetFacades{};
  std::string key() const;
};
struct Costs {
  double site{}, survey{}, roads{}, junctions{}, blocks{}, parcels{},
      buildings{}, utilities{}, farms{}, irrigation{};
};
struct Snapshot {
  Site site;
  std::optional<Grid> grid;
  Graph graph;
  // Compact registry for Block::edges and Parcel::edge, even without Streets.
  std::vector<Id> roadIds;
  Pavement pavement;
  Blocks blocks;
  std::vector<LocalZone> zones;
  std::vector<Parcel> parcels;
  std::vector<Field> fields; // whole-settlement Lots only
  std::vector<Building> buildings;
  Utilities utilities;
  std::vector<Plant> plants;
  Irrigation irrigation;
  Costs ms;
  Id residents{}, offsite{};
};
Snapshot generate(const Request &);
using Lease = std::shared_ptr<const Snapshot>;
// ResourceManager must outlive this single-owner stream. Leases may outlive it.
class Stream {
  ResourceManager &resources_;
  struct Entry {
    std::string key;
    Lease data;
  };
  std::deque<Entry> cache_;
  std::optional<ResourceHandle<Snapshot>> pending_;
  std::string key_;
  Lease active_;

public:
  explicit Stream(ResourceManager &resources) : resources_(resources) {}
  ~Stream() { cancel(); }
  Stream(const Stream &) = delete;
  void request(Request);
  void cancel();
  bool poll();
  Lease wait();
  Lease active() const { return active_; }
};
} // namespace omg::city
