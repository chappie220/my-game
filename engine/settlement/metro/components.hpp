#pragma once
#include <algorithm>
#include <cstddef>
#include <numeric>
#include <vector>

namespace omg::city::metro {
class Components {
  std::vector<unsigned> parents;

public:
  explicit Components(std::size_t n) : parents(n) {
    std::iota(parents.begin(), parents.end(), 0);
  }
  unsigned find(unsigned i) {
    while (i != parents.at(i)) {
      parents[i] = parents[parents[i]];
      i = parents[i];
    }
    return i;
  }
  void join(unsigned a, unsigned b) {
    auto i = find(a), j = find(b);
    parents[std::max(i, j)] = std::min(i, j);
  }
  unsigned count() {
    unsigned result = 0;
    for (unsigned i = 0; i < parents.size(); ++i)
      result += i == parents[i];
    return result;
  }
};
} // namespace omg::city::metro
