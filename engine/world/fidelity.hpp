#pragma once
#include <array>
#include <cstdint>
namespace omg::world {
enum class Fidelity { Local, Street, District, Region, Distant };
enum class Quality { Low, Medium, High };
struct Budget {
  double range, shadow, detail;
  unsigned uploadMiB;
};
constexpr std::array<Budget, 3> budgets{
    {{680, 58, .68, 24}, {1160, 92, .86, 48}, {1750, 152, 1., 96}}};
struct Controller {
  Quality quality{Quality::High};
  double pressure{1.};
  void observe(double frameSeconds);
  Budget budget() const;
  Fidelity select(double meters, double cosine, double speed) const;
};
// A single owner holds the authoritative state. Different detail levels
// change the batching cadence, never copy a simulation into another owner.
struct Schedule {
  Fidelity tier{Fidelity::Local};
  std::uint64_t through{};
  template <class Run>
  void update(std::uint64_t now, Fidelity next, Run run, bool flush = false) {
    constexpr std::array<unsigned, 5> batch{1, 2, 5, 15, 60};
    auto stride = batch[unsigned(next)];
    if (flush || next != tier || now - through >= stride) {
      while (through < now) {
        run(++through);
      }
    }
    tier = next;
  }
};
} // namespace omg::world
