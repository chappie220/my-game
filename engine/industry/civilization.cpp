#include "engine/industry/civilization.hpp"
#include "engine/core/wide_integer.hpp"
#include "engine/industry/supply_chain.hpp"
#include "engine/transport/maritime.hpp"
#include <cassert>

namespace omg::industry {
namespace {
using enum TradeCity;
using enum FreightMode;
using enum SectorRecipe::Source;
using S = Sector;
using P = Product;
using G = economy::Good;
using Wide = Int128;
constexpr RegionProfile profiles[]{
    {"Guangzhou / comprehensive",
     {S::Automotive, S::Food, S::Paper, S::TransportEquipment}},
    {"Shenzhen / technology R&D",
     {S::Electronics, S::Robotics, S::Pharmaceuticals, S::Machinery}},
    {"Dongguan / manufacturing",
     {S::Electronics, S::Machinery, S::Textiles, S::Paper}},
    {"Foshan / industrial",
     {S::BuildingMaterials, S::Machinery, S::Steel, S::Automotive}},
    {"Zhuhai / coastal",
     {S::TransportEquipment, S::Food, S::Pharmaceuticals, S::Chemicals}},
    {"Resource mining", {S::Mining, S::Energy, S::Steel, S::BuildingMaterials}},
    {"Port heavy industry",
     {S::TransportEquipment, S::Refining, S::Chemicals, S::Steel}},
    {"Agricultural town", {S::Food, S::Paper, S::Textiles, S::Recycling}},
    {"Research and education",
     {S::Electronics, S::Robotics, S::Pharmaceuticals, S::Recycling}}};
constexpr TradeCenter centers[]{{"Industrial City", profiles[5]},
                                {"Harbor City", profiles[6]},
                                {"Alpine Tech City", profiles[8]}};

// One lot is one tonne-equivalent including packaging and by-products.
// Splitting a process into more outputs never creates additional mass.
constexpr SectorRecipe plants[]{
    {S::Mining, Industrial, P::Concentrate, G::Ore, Regional},
    {S::Energy, Industrial, P::EnergyCoal, G::Coal, Regional},
    {S::Refining, Harbor, P::Fuel, G::Crude, Regional},
    {S::Steel,
     Industrial,
     P::Steel,
     G::Steel,
     Factory,
     {P::Concentrate, P::EnergyCoal},
     2},
    {S::BuildingMaterials, Industrial, P::Cement, G::Limestone, Regional},
    {S::Chemicals, Harbor, P::Resin, G::Resin, Factory, {P::Fuel}, 1},
    {S::Chemicals, Harbor, P::Plastic, G::Plastic, Factory, {P::Resin}, 1, 2},
    {S::Chemicals, Harbor, P::Rubber, G::Rubber, Factory, {P::Resin}, 1, 2},
    {S::Machinery,
     Industrial,
     P::Machinery,
     G::Machinery,
     Factory,
     {P::Steel},
     1},
    {S::Automotive,
     Industrial,
     P::Cars,
     G::Cars,
     Factory,
     {P::Machinery, P::Rubber, P::Chips},
     3},
    {S::Electronics,
     Alpine,
     P::Chips,
     G::Chips,
     Factory,
     {P::RecoveredMetal, P::ReclaimedWater},
     2},
    {S::Electronics,
     Alpine,
     P::Electronics,
     G::Devices,
     Factory,
     {P::Chips, P::Plastic},
     2},
    {S::Robotics,
     Alpine,
     P::Robots,
     G::Robots,
     Factory,
     {P::Electronics, P::Steel},
     2},
    {S::Food, Harbor, P::Food, G::Crop, Regional},
    {S::Food, Harbor, P::Cold, G::Cold, Factory, {P::Food}, 1},
    {S::Textiles,
     Harbor,
     P::Textiles,
     G::Consumer,
     Factory,
     {P::Plastic},
     1,
     2},
    {S::Paper, Harbor, P::Paper, G::Timber, Regional},
    {S::Pharmaceuticals,
     Alpine,
     P::Drugs,
     G::Consumer,
     Factory,
     {P::Cold, P::ReclaimedWater},
     2},
    {S::Pharmaceuticals,
     Alpine,
     P::MedicalDevices,
     G::Equipment,
     Factory,
     {P::Drugs, P::Chips},
     2},
    {S::Recycling, Alpine, P::RecoveredMetal, G::Ore, Waste},
    {S::Recycling, Alpine, P::ReclaimedWater, G::Consumer, Sewage},
    {S::TransportEquipment,
     Harbor,
     P::Ships,
     G::Ships,
     Factory,
     {P::Steel, P::Rubber},
     2,
     3},
    {S::TransportEquipment,
     Industrial,
     P::Trains,
     G::Equipment,
     Factory,
     {P::Steel, P::Machinery},
     2,
     2},
    {S::TransportEquipment,
     Alpine,
     P::Aircraft,
     G::Equipment,
     Factory,
     {P::Steel, P::Electronics},
     2}};
static_assert(std::size(plants) == unsigned(P::Count));
static_assert([] {
  for (unsigned i = 0; i < std::size(plants); ++i) {
    auto &p = plants[i];
    if (unsigned(p.output) != i || (p.source == Factory) != (p.count > 0) ||
        !p.period || p.count > p.inputs.size())
      return false;
  }
  return true;
}());

// F2 carries mill steel outbound in Cargo. These contracts book the
// returning six wagons. Scheduled freighters on C1 and A1 are independent
// of the player's bulk vessel and passenger flight.
constexpr TradeLane lanes[]{{F2, Harbor, Industrial, P::Chips, 3},
                            {F2, Harbor, Industrial, P::Rubber, 3},
                            {C1, Harbor, Alpine, P::Steel, 6},
                            {C1, Harbor, Alpine, P::Plastic, 6},
                            {C1, Alpine, Harbor, P::Robots, 12},
                            {A1, Alpine, Harbor, P::Chips, 4},
                            {A1, Alpine, Harbor, P::MedicalDevices, 2},
                            {A1, Harbor, Alpine, P::Cold, 2}};
static_assert(std::size(lanes) == Civilization{}.contracts.size());
constexpr unsigned storage = 24;
constexpr Id steelReserve = 12;
constexpr unsigned stepTicks = 120;
constexpr unsigned maxEta =
    300000; // longest 6500 km C1 passage at 12 m/s + handling
constexpr Id maxSteps =
    1000000000000; // over sixty millennia of two-second steps
constexpr unsigned index(P product) { return unsigned(product); }
CityMarket::Bin &bin(Civilization &c, TradeCity city, P product) {
  return c.markets[unsigned(city)].stock[index(product)];
}

void produce(Civilization &c, SupplyChain &chain,
             const energy::Allocation &power) {
  // Rotate first claim to shared inputs between plants every shift.
  for (unsigned k = 0; k < std::size(plants); ++k) {
    auto i = (k + c.steps / Civilization::shift) % std::size(plants);
    auto &p = plants[i];
    // Stagger lines sharing a feedstock, such as the two resin consumers.
    if ((c.steps / Civilization::shift) % p.period != i % p.period)
      continue;
    auto &out = bin(c, p.city, p.output).available;
    unsigned n = std::min((storage - out) / p.yield(),
                          tradeCenter(p.city).profile.capacity(p.sector));
    switch (p.source) {
    case Regional:
      if (p.sector == S::Mining && !chain.mineOpen)
        continue;
      if (p.sector == S::Energy && power.balance.generated == 0)
        continue;
      n = std::min(n, chain.bin(p.priceIndex).available);
      for (unsigned j = 0; j < n; ++j)
        if (!chain.issue(p.priceIndex))
          throw std::logic_error("missing regional material");
      break;
    case Waste:
      if (!power.recycled)
        continue;
      break;
    case Sewage:
      if (!power.treated)
        continue;
      break;
    case Factory:
      for (unsigned j = 0; j < p.count; ++j)
        n = std::min(n, bin(c, p.city, p.inputs[j]).available);
      for (unsigned j = 0; j < p.count; ++j)
        bin(c, p.city, p.inputs[j]).available -= n;
      break;
    }
    out += n * p.yield();
    c.batches[i] += n;
  }
}
void localSales(Civilization &c, const economy::Market &market) {
  for (unsigned city = 0; city < c.markets.size(); ++city) {
    for (auto &p : plants) {
      auto &b = c.markets[city].stock[index(p.output)];
      // Keep a wholesale buffer for plant inputs and exports. Household
      // purchases clear final goods, including imported robots and devices.
      bool retail = p.output == P::Cars || p.output == P::Cement ||
                    p.output == P::Paper || p.output == P::Textiles ||
                    p.output == P::Ships || p.output == P::Trains ||
                    p.output == P::Aircraft ||
                    ((p.output == P::Robots || p.output == P::MedicalDevices) &&
                     city == unsigned(Harbor));
      unsigned reserve = retail ? 0 : 12;
      if (b.available <= reserve)
        continue;
      unsigned demand = (retail ? 3 : 2) * market.demandBP / 10000;
      auto sold = std::min(b.available - reserve, demand);
      b.available -= sold;
      b.sales += sold;
    }
  }
}
void receiveSteel(Civilization &c, transport::Cargo &cargo,
                  const transport::Shipping &ship) {
  auto &port = bin(c, Harbor, P::Steel).available;
  if (cargo.harborStock > steelReserve) {
    auto n = unsigned(
        std::min<Id>(storage - port, cargo.harborStock - steelReserve));
    port += n;
    cargo.harborStock -= n;
    c.harborSteel += n;
  }
  auto &alpine = bin(c, Alpine, P::Steel).available;
  assert(ship.delivered >= c.alpineSteel);
  auto n =
      unsigned(std::min<Id>(storage - alpine, ship.delivered - c.alpineSteel));
  alpine += n;
  c.alpineSteel += n;
}
void settle(Civilization &c, const TradeLane &lane, FreightAccount &account) {
  auto &waybill = account.pending;
  auto &in = bin(c, lane.to, lane.product).available;
  // A player delivery may fill the dock before the scheduled freighter
  // arrives. Keep it on board with its original price until there is room.
  if (in + waybill.lots > storage)
    return;
  auto cost = waybill.price * waybill.lots;
  c.markets[unsigned(lane.from)].net += cost;
  c.markets[unsigned(lane.to)].net -= cost;
  account.turnover += cost;
  account.settled = waybill.id;
  account.delivered += waybill.lots;
  in += waybill.lots;
  waybill = {};
}
void order(Civilization &c, const TradeLane &lane, FreightAccount &account,
           const economy::Market &market, unsigned duration) {
  auto &out = bin(c, lane.from, lane.product).available;
  auto stock = bin(c, lane.to, lane.product).available;
  constexpr unsigned target = 12;
  if (!out || stock >= target)
    return;
  unsigned n = std::min({lane.capacity, out, target - stock});
  auto proxy = plants[index(lane.product)].priceIndex;
  auto price = market.price(proxy, stock);
  account.pending = {account.settled + 1, n, duration, price};
  out -= n;
}
} // namespace

unsigned RegionProfile::capacity(Sector sector) const {
  return std::ranges::find(specialties, sector) == specialties.end() ? 1 : 2;
}
std::span<const RegionProfile> regionProfiles() { return profiles; }
const TradeCenter &tradeCenter(TradeCity city) {
  return centers[unsigned(city)];
}
std::span<const SectorRecipe> sectorRecipes() { return plants; }
std::span<const TradeLane> tradeLanes() { return lanes; }

void Civilization::advance(SupplyChain &chain, const energy::Allocation &power,
                           transport::Cargo &cargo,
                           const transport::Shipping &ship,
                           const transport::AirRoute &air) {
  if (steps == maxSteps)
    throw std::overflow_error("industrial trade clock");
  ++steps;
  if (power.reasons & (bit(PauseReason::Shutdown) | bit(PauseReason::Freight)))
    return;
  bool clearing = steps % shift == 0;
  if (clearing) {
    receiveSteel(*this, cargo, ship);
    if (!power.reasons)
      produce(*this, chain, power);
  }
  static const transport::Diagram diagram(transport::Train::F2);
  auto span = diagram.cycle() / 2;
  auto phase = cargo.tick % diagram.cycle();
  for (unsigned i = 0; i < contracts.size(); ++i) {
    auto &a = contracts[i];
    auto &lane = lanes[i];
    if (a.pending.id) {
      if (a.pending.eta > 1)
        --a.pending.eta;
      else
        settle(*this, lane, a);
    }
    if (a.pending.id)
      continue;
    if (lane.mode == F2) {
      if (phase > span && phase <= span + stepTicks)
        order(*this, lane, a, chain.market,
              (diagram.cycle() - phase + stepTicks) / stepTicks);
    } else if (clearing) {
      Id ticks =
          lane.mode == C1 ? transport::Shipping::span(air) : air.duration;
      order(*this, lane, a, chain.market,
            unsigned((ticks + stepTicks - 1) / stepTicks));
    }
  }
  if (clearing)
    localSales(*this, chain.market);
}

TradeStatus Civilization::status() const {
  TradeStatus s{};
  s.rail.delivered = harborSteel;
  s.sea.delivered = alpineSteel;
  for (unsigned i = 0; i < contracts.size(); ++i) {
    auto &a = contracts[i];
    auto &flow = lanes[i].mode == F2   ? s.rail
                 : lanes[i].mode == C1 ? s.sea
                                       : s.air;
    flow.delivered += a.delivered;
    flow.inTransit += a.pending.lots;
    auto eta = a.pending.eta * 2;
    if (eta && (!flow.eta || eta < flow.eta))
      flow.eta = eta;
  }
  for (auto &m : markets)
    for (auto &b : m.stock)
      s.npcSales += b.sales;
  for (auto n : batches)
    s.batches += n;
  return s;
}
bool Civilization::suppliedBy(const SupplyChain &chain) const {
  for (auto &p : plants)
    if (p.source == Regional &&
        batches[index(p.output)] > chain.bin(p.priceIndex).delivered)
      return false;
  return true;
}
bool Civilization::conserved() const {
  if (steps > maxSteps)
    return false;
  auto shifts = steps / shift;
  if (harborSteel > shifts * storage || alpineSteel > shifts * storage)
    return false;
  // Reconstruct each SKU at each destination independently from production,
  // consumption, settled freight, pending exports and local sales.
  Wide expected[3][unsigned(P::Count)]{};
  Wide cash[3]{};
  expected[unsigned(Harbor)][index(P::Steel)] = harborSteel;
  expected[unsigned(Alpine)][index(P::Steel)] = alpineSteel;
  for (auto &p : plants) {
    auto n = batches[index(p.output)];
    auto phase = index(p.output) % p.period;
    auto runs = shifts / p.period + (phase && shifts % p.period >= phase);
    if (n > runs * tradeCenter(p.city).profile.capacity(p.sector))
      return false;
    auto &city = expected[unsigned(p.city)];
    city[index(p.output)] += Wide(n) * p.yield();
    for (unsigned i = 0; i < p.count; ++i)
      city[index(p.inputs[i])] -= n;
  }
  for (unsigned i = 0; i < contracts.size(); ++i) {
    auto &a = contracts[i];
    auto &lane = lanes[i];
    auto &p = a.pending;
    auto price =
        economy::commodity(plants[index(lane.product)].priceIndex).cents;
    if (a.settled > steps / shift || a.delivered < a.settled ||
        a.delivered > a.settled * lane.capacity ||
        Wide(a.turnover) < Wide(a.delivered) * price / 2 ||
        Wide(a.turnover) > Wide(a.delivered) * price * 23 / 10)
      return false;
    if (p.id) {
      if (p.id != a.settled + 1 || !p.lots || p.lots > lane.capacity ||
          !p.eta || p.eta > maxEta || p.price < price / 2 ||
          p.price > price * 23 / 10)
        return false;
    } else if (p != economy::Contract{})
      return false;
    auto k = index(lane.product);
    expected[unsigned(lane.from)][k] -= Wide(a.delivered) + p.lots;
    expected[unsigned(lane.to)][k] += a.delivered;
    cash[unsigned(lane.from)] += a.turnover;
    cash[unsigned(lane.to)] -= a.turnover;
  }
  for (unsigned i = 0; i < markets.size(); ++i) {
    if (markets[i].net != cash[i])
      return false;
    for (unsigned k = 0; k < batches.size(); ++k) {
      auto &b = markets[i].stock[k];
      if (b.available > storage ||
          expected[i][k] != Wide(b.available) + b.sales)
        return false;
    }
  }
  return true;
}
} // namespace omg::industry
