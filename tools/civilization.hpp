#pragma once
#include <iosfwd>

namespace omg::city {
struct GlobalPlan;
// Export a generated atlas as a standalone equirectangular SVG.
void writeMap(std::ostream &, const GlobalPlan &);
int auditCenters(const GlobalPlan &);
} // namespace omg::city
