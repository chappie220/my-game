#pragma once
#include "engine/economy/contracts.hpp"
#include <span>

namespace omg::transport {
struct Cargo;
struct Shipping;
struct AirRoute;
} // namespace omg::transport
namespace omg::energy {
struct Allocation;
}
namespace omg::industry {
struct SupplyChain;

enum class Sector {
  Mining,
  Energy,
  Refining,
  Steel,
  BuildingMaterials,
  Chemicals,
  Machinery,
  Automotive,
  Electronics,
  Robotics,
  Food,
  Textiles,
  Paper,
  Pharmaceuticals,
  Recycling,
  TransportEquipment,
  Count
};
enum class Product {
  Concentrate,
  EnergyCoal,
  Fuel,
  Steel,
  Cement,
  Resin,
  Plastic,
  Rubber,
  Machinery,
  Cars,
  Chips,
  Electronics,
  Robots,
  Food,
  Cold,
  Textiles,
  Paper,
  Drugs,
  MedicalDevices,
  RecoveredMetal,
  ReclaimedWater,
  Ships,
  Trains,
  Aircraft,
  Count
};
enum class TradeCity { Industrial, Harbor, Alpine };
enum class FreightMode { F2, C1, A1 };
struct RegionProfile {
  std::string_view name;
  std::array<Sector, 4> specialties;
  unsigned capacity(Sector) const;
};
struct TradeCenter {
  std::string_view name;
  RegionProfile profile;
};
std::span<const RegionProfile> regionProfiles();
const TradeCenter &tradeCenter(TradeCity);

struct SectorRecipe {
  Sector sector;
  TradeCity city;
  Product output;
  economy::Good priceIndex;
  // Raw material drawn from the regional supply chain, an environmental
  // stream, or a fixed bill of local and imported intermediates.
  enum class Source { Regional, Waste, Sewage, Factory } source;
  std::array<Product, 3> inputs{};
  unsigned count{};
  unsigned period{1}; // shifts between starts on the same line
  constexpr unsigned yield() const { return count ? count : 1; }
};
std::span<const SectorRecipe> sectorRecipes();
struct TradeLane {
  FreightMode mode;
  TradeCity from, to;
  Product product;
  unsigned capacity;
};
std::span<const TradeLane> tradeLanes();

struct CityMarket {
  struct Bin {
    unsigned available{};
    economy::Id sales{};
    bool operator==(const Bin &) const = default;
  };
  std::array<Bin, unsigned(Product::Count)> stock{};
  economy::Cents net{};
  bool operator==(const CityMarket &) const = default;
};
struct FreightAccount {
  economy::Contract pending; // unit price locked at dispatch, ETA in 2 s steps
  economy::Id settled{}, delivered{};
  economy::Cents turnover{};
  bool operator==(const FreightAccount &) const = default;
};
struct TradeStatus {
  struct Flow {
    economy::Id delivered{};
    unsigned inTransit{}, eta{}; // tonnes and seconds
  };
  Flow rail, sea, air;
  economy::Id npcSales{}, batches{};
};
struct Civilization {
  economy::Id steps{}, harborSteel{}, alpineSteel{};
  std::array<CityMarket, 3> markets{};
  std::array<economy::Id, unsigned(Product::Count)> batches{};
  std::array<FreightAccount, 8> contracts{};
  static constexpr unsigned rowCount = 1 + 3 + unsigned(Product::Count) + 8;
  static constexpr unsigned shift = 300; // ten minutes of regional time
  bool operator==(const Civilization &) const = default;
  void advance(SupplyChain &, const energy::Allocation &, transport::Cargo &,
               const transport::Shipping &, const transport::AirRoute &);
  TradeStatus status() const;
  bool conserved() const;
  bool suppliedBy(const SupplyChain &) const;
  template <class IO> void rows(IO &io) { records(io, *this); }
  template <class IO> void rows(IO &io) const { records(io, *this); }

private:
  template <class IO, class State> static void records(IO &io, State &s) {
    io.row(s.steps, s.harborSteel, s.alpineSteel);
    for (auto &m : s.markets)
      io.row(m.net);
    for (unsigned i = 0; i < s.batches.size(); ++i) {
      auto &a = s.markets[0].stock[i], &b = s.markets[1].stock[i],
           &c = s.markets[2].stock[i];
      io.row(s.batches[i], a.available, a.sales, b.available, b.sales,
             c.available, c.sales);
    }
    for (auto &record : s.contracts) {
      auto &p = record.pending;
      io.row(p.id, p.lots, p.eta, p.price, record.settled, record.delivered,
             record.turnover);
    }
  }
};
} // namespace omg::industry
