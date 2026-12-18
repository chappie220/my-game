#pragma once
#include "engine/settlement/industry.hpp"
#include <array>
namespace omg::energy {
enum class Kind { Nuclear, Coal, Gas, Hydro, Wind, Solar, Geothermal, Biomass };
enum Resource : unsigned {
  Cooling = 1,
  Metro = 2,
  CoalMine = 4,
  Rail = 8,
  Port = 16,
  GasMain = 32,
  River = 64,
  Canyon = 128,
  Reservoir = 256,
  Windy = 512,
  Offshore = 1024,
  Sunny = 2048,
  Flat = 4096,
  Geothermal = 8192,
  Farms = 16384,
  Forest = 32768
};
struct Profile {
  std::string_view hall, equipment, resource;
  double mw, inputPerMWh;
  unsigned required, any;
  bool fits(unsigned site) const {
    return (site & required) == required && (!any || (site & any));
  }
};
const Profile &profile(Kind);
enum class Condition { Online, Inspection, Maintenance, Fault };
struct Generator {
  Kind kind;
  city::Id node;
  Condition condition{Condition::Online};
  double resourceFraction{1};
  double loadMW{}, outputMW{}, inputPerHour{};
  double available() const;
  void dispatch(double load);
};
} // namespace omg::energy
