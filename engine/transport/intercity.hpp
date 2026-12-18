#pragma once
#include "engine/employment/tasks.hpp"
#include "engine/transport/timetable.hpp"
#include "engine/underground/occupancy.hpp"
namespace omg::industry {
struct SupplyChain;
}
namespace omg::transport {
inline constexpr double runLength = 24576., platformY = -80., carPitch = 24.,
                        boreStart = 15360., boreEnd = 17152.;
enum class Train { None, G101, K201, F2, Shuttle };
enum class Aspect { Clear, Approach, Stop };
struct Movement {
  double station{}, velocity{}, door{};
  bool returning{};
  unsigned remaining{};
  Id trip{};
  bool open() const { return door == 1.; }
  double progress() const { return returning ? runLength - station : station; }
};
struct Diagram {
  struct Ramp {
    double at, speed, start, acceleration;
  };
  std::vector<Ramp> ramps;
  unsigned dwell{}, travel{};
  Diagram(Train);
  unsigned cycle() const { return 2 * (dwell + travel); }
  Movement position(Id, double fraction = 0.) const;
};
struct Section {
  double station;
  std::array<Frame, 4> paths;
  bool tunnel;
};
struct Corridor {
  Id seed;
  double start, amplitude;
  static constexpr double separation = 5.2;
  double end() const { return start + runLength; }
  Diagram express{Train::G101}, local{Train::K201}, goods{Train::F2};
  Corridor(Id, double, underground::Index &);
  Section section(double) const;
  Frame path(double u, unsigned lane) const;
  Frame car(Train, const Movement &, double offset) const;
  Frame shuttle(Id) const;
  Id vehicle(Train) const;
  static bool tunnel(double u) { return u >= boreStart && u < boreEnd; }
  static unsigned limit(double);
  static int block(double u) { return int(std::floor(u / 512.)); }
  static Aspect signal(double u, double occupied, bool shutdown);
  Aspect cabSignal(const Movement &, bool shutdown) const;
};
struct Cargo {
  Id tick{}, waybill{}, received{}, exported{}, harborStock{};
  unsigned load{}, staged{};
  bool operator==(const Cargo &) const = default;
  void advance(industry::SupplyChain &, const Diagram &, bool);
  bool deliver(Id);
};
struct Run {
  Id tick{};
  bool authorized{}, limited{}, automaticStop{}, violation{}, returning{},
      manualStop{};
  double error{};
  // Position on the nominal speed profile, with a fractional 60 Hz step
  // for driving below line speed. The governor set point is in km/h.
  double fraction{}, governor{300};
  Movement motion(const Diagram &) const;
  bool operator==(const Run &) const = default;
  bool driving(const employment::Employment &) const;
  void claim(employment::Employment &, const Movement &);
  void relieve(employment::Employment &);
  void resume(employment::Employment &, const Movement &);
  void dispatch(const Movement &, bool red);
  void brake(const Movement &);
  void step(employment::Employment &, const Diagram &, bool red, bool ready);
  unsigned handoff(employment::Employment &, const Movement &);
};
struct Journey {
  Run duty;
  Cargo freight;
  Train aboard{};
  Id trainId{}, localDelay{};
  V local{};
  bool seated{}, ticket{}, cab{};
  bool operator==(const Journey &) const = default;
  bool train() const { return aboard == Train::G101 || aboard == Train::K201; }
  Movement motion(const Corridor &, Train, Id worldTick) const;
  Frame frame(const Corridor &, Id worldTick) const;
  static double coachAt(double x) {
    return carPitch * (std::floor(x / carPitch) + .5);
  }
  static bool door(double x) {
    return std::abs(std::abs(x - coachAt(x)) - 8) < .59 && std::abs(x) < 36;
  }
  bool clear(Point) const;
};
} // namespace omg::transport
