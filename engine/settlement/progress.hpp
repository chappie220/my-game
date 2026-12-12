#pragma once
#include "engine/settlement/model.hpp"
#include <string>

namespace omg::city {
enum class Stage {
  Scan,
  Classification,
  Agriculture,
  Candidate,
  Land,
  Roads,
  Reconcile,
  Settlement,
  Detail
};
enum class Progress { Waiting, Running, Complete, Failed, Cancelled };
struct RegionProgress {
  Id id{};
  Stage stage{};
  Progress state{};
  int priority{};
  unsigned dependencies{}, attempts{}, retries{};
  std::string error;
};
} // namespace omg::city
