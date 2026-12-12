#pragma once
#include "engine/settlement/metro/plan.hpp"

namespace omg::city::metro {
// Called exactly once in dependency order, before publishing a const plan.
void survey(Plan &, Point approach);
void grow(Plan &);
void divide(Plan &);
void connect(Plan &);
void program(Plan &);
void balance(Plan &);
} // namespace omg::city::metro
