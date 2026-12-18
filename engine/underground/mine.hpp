#pragma once
#include "engine/geology/deposits.hpp"
#include "engine/underground/cave.hpp"
namespace omg::underground {
struct Mine {
  Passage drift;
  geology::Deposit seam;
};
std::expected<Mine, Unbuilt> prospect(const geology::Survey &,
                                      std::optional<double> freightY);
} // namespace omg::underground
