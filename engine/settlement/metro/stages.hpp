#pragma once
#include "engine/settlement/metro/plan.hpp"

namespace omg::city::metro {
struct LandShortfall : std::runtime_error {
  using std::runtime_error::runtime_error;
};
// Preferred gross m² per resident in a low-rise town. Actual floor plates
// decide whether a smaller, isolated terrace can house the same population.
inline constexpr double compactTownArea = 180.;
// Run in dependency order, before publishing a const plan.
std::vector<Link> surveyCrossings(const Plan &);
std::vector<Link> survey(Plan &, Point approach);
void grow(Plan &, const GlobalPlan &, Options requested,
          std::vector<Link> bridges);
void woodland(Plan &);
void divide(Plan &);
void transition(Plan &, const GlobalPlan &);
void streetDensity(Plan &);
bool gradeHeights(Plan &);
void connect(Plan &);
void program(Plan &);
void balance(Plan &);
} // namespace omg::city::metro
