#pragma once
#include <array>
#include <vector>
#include <limits>
#include <memory_resource>
#include <span>
#include <string>

namespace omg::layout {

enum Category {
#define X(name, w, h, d) name,
#include "registry.def"
#undef X
    count
};

struct Asset {
    const char *name;
    double w, h, d;
    bool non_blocking;
};
inline constexpr std::array<Asset, count> registry{{
#define X(name, w, h, d) {#name, w, h, d, name == rug},
#include "registry.def"
#undef X
}};

// All coordinates in metres, world XY, Z up. Positions are not normalised here.
// Door threshold centre on clear wall face; n points inward.
struct Door {
    double x, y, nx, ny, width;
    bool stairs = false;
    double reserve_x = std::numeric_limits<double>::quiet_NaN();
    double reserve_y = std::numeric_limits<double>::quiet_NaN();
};
struct Room {
    double x, y, w, d, z; // horizontal centre, clear spans, finished floor level
    int type;
    std::vector<Door> doors;
    // Optional clear strip on the -X, +X, -Y, +Y edges for tall furniture.
    // Not model conditioning; detached houses keep their current behavior.
    std::array<double, 4> tall_clearance{};
    double tall_threshold = std::numeric_limits<double>::infinity();
};
struct Item {
    int cat, slot;                   // registry category; -1 => semantic completion
    double x, y, z, w, d, h, fx, fy; // bottom centre and unit world front direction
    bool non_blocking;
};
struct Result {
    std::pmr::vector<Item> items;
    int raw{}, kept{}, inserted{}, dropped{};
    bool core{};
    int micro_moved{};
    double displacement{};
    bool raw_core{};
    bool raw_labels{};
    int near_12cm{}, raw_exact{}; // matched XY centres <=12 cm; centre and front unchanged to 1e-6
};
struct LayoutScore {
    double score, displacement, cohesion, clearances, circulation;
};
LayoutScore score_projected(const Room &, const Result &, std::pmr::memory_resource *);
struct Validation {
    bool ok{};
    int reached{}, walkable{};
    const char *reason = "";
};
std::array<float, 35> condition(const Room &);
Result decode(const Room &, std::span<const float>,
              std::pmr::memory_resource * = std::pmr::get_default_resource()); // 24*(18+9) row-major
// Check circulation for additional asset footprints outside the training registry.
Validation clearance(const Room &, std::span<const Item>);
Validation validate(const Room &, std::span<const Item>);
bool core_group(const Room &, std::span<const Item>);

} // namespace omg::layout
