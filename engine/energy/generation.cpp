#include "engine/energy/generation.hpp"
#include <cassert>
namespace omg::energy {
const Profile &profile(Kind kind) {
  static constexpr Profile types[]{
      {"containment dome", "steam island", "fuel units", 1100, .001,
       Metro | Cooling, 0},
      {"boiler tower", "pulverizer", "coal t", 600, .36, 0,
       CoalMine | Rail | Port},
      {"heat recovery hall", "combined cycle", "gas m3", 240, 196, GasMain, 0},
      {"dam powerhouse", "runner", "flow m3", 320, 5100, River,
       Canyon | Reservoir},
      {"tower field", "wind rotor", "wind index", 62, 1, Windy,
       Flat | Offshore},
      {"solar canopy", "inverter", "solar index", 12, 1, Sunny | Flat, 0},
      {"well field", "flash separator", "steam t", 55, 7, Geothermal, 0},
      {"digesters", "biogas engine", "biomass t", 24, 1, 0, Farms | Forest}};
  return types[unsigned(kind)];
}
double Generator::available() const {
  assert(node && resourceFraction >= 0 && resourceFraction <= 1);
  return profile(kind).mw * resourceFraction *
         (condition == Condition::Online       ? 1.
          : condition == Condition::Inspection ? .25
                                               : 0.);
}
void Generator::dispatch(double load) {
  assert(load >= 0);
  loadMW = load;
  outputMW = std::min(load, available());
  inputPerHour = outputMW * profile(kind).inputPerMWh;
}
} // namespace omg::energy
