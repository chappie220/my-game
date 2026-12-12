#pragma once
#include "engine/settlement/model.hpp"
#include <filesystem>
#include <map>
namespace omg::city {
struct Edit {
  bool demolished{};
  unsigned rgb{}; // 0xRRGGBB linear facade
  bool operator==(const Edit &) const = default;
};
struct Changes {
  Id base{}, revision{};
  std::map<Id, Edit> parcels;
  bool operator==(const Changes &) const = default;
};
using Migration = std::function<Changes(const Changes &, Id)>;
Changes readChanges(const std::filesystem::path &, Id base,
                    Migration migrate = {});
// Export migrated values as a new revision sequence without replacing an
// existing journal.
Changes exportChanges(const std::filesystem::path &, const Changes &);
void appendChange(const std::filesystem::path &, Changes &, Id parcel, Edit);
} // namespace omg::city
