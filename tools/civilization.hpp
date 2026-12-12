#pragma once
#include <filesystem>
#include <iosfwd>

namespace omg::city {
struct GlobalPlan;
struct Study;
void studyReport(const Study &, const std::filesystem::path &);
// Export a generated atlas as a standalone equirectangular SVG.
void writeMap(std::ostream &, const GlobalPlan &);
int auditCenters(const GlobalPlan &);
} // namespace omg::city
