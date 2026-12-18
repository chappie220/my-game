#pragma once
#include "engine/industry/supply_chain.hpp"
namespace omg::employment {
enum class Station { Switchyard, Cooling, Turbine, Control, Pump };
struct ServiceOrder {
  std::array<unsigned, 3> readings{};
  bool failedTest{};
  std::string_view use(Station, Employment &, energy::Controls &,
                       industry::SupplyChain &, const energy::Allocation &);
  bool operator==(const ServiceOrder &) const = default;
};
} // namespace omg::employment
