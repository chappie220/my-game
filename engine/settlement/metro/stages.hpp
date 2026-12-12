#pragma once
#include "engine/settlement/metro/plan.hpp"

namespace omg::city::metro {
struct LandShortfall : std::runtime_error {
  using std::runtime_error::runtime_error;
};
// Gross m² per resident at the compact end of a low-rise town.
inline constexpr double compactTownArea = 180.;
// Run in dependency order, before publishing a const plan.
void survey(Plan &, Point approach);
void grow(Plan &, const GlobalPlan &, Options requested);
void woodland(Plan &);
void divide(Plan &);
void transition(Plan &, const GlobalPlan &);
void streetDensity(Plan &);
bool gradeHeights(Plan &);
void connect(Plan &);
void program(Plan &);
void balance(Plan &);
} // namespace omg::city::metro
