#pragma once
#include "engine/architecture/campus.hpp"
#include "engine/underground/laboratory.hpp"
#include "engine/underground/mine.hpp"
#include "engine/underground/volume.hpp"
namespace omg::architecture {
struct Research {
  geology::Survey survey;
  underground::Index occupancy;
  underground::Laboratory lab;
  underground::Mine mine;
  std::array<underground::Passage, 4> routes;
  mutable std::array<std::shared_ptr<const underground::Volume>, 4> volumes;
  Research(const Campus &, const city::Snapshot &, const planet::Definition &);
  const underground::Volume &volume(unsigned i) const;
  std::optional<unsigned> branch(Point) const;
  std::optional<double> ground(Point, const underground::Lift &) const;
  double daylight(Point, const underground::Lift &) const;
};
} // namespace omg::architecture
