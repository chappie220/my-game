#pragma once
#include <iosfwd>

namespace omg::city {
struct GlobalPlan;
void inspect(std::ostream &, const GlobalPlan &);
} // namespace omg::city
