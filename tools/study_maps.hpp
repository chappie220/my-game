#pragma once
#include <filesystem>
namespace omg::city {
struct Study;
struct GlobalPlan;
struct Config;
struct Snapshot;
void writeStudyMaps(const std::filesystem::path &directory, const Study &,
                    const GlobalPlan &, const Config &, const Snapshot &);
} // namespace omg::city
