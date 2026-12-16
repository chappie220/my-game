#pragma once
#include <random>
#include <string>
#include <vector>

namespace omg::train {
struct Example {
    std::vector<float> condition, target;
};
using Simulator = Example (*)(std::mt19937 &);
int run(const std::string &name, unsigned slots, unsigned categories, Simulator);
} // namespace omg::train
