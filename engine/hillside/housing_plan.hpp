#pragma once
#include <array>
#include <span>
#include <vector>

namespace omg::home {
// World XY in metres, Z up. Exterior edges include full .20 m walls.
// All interior rectangles are clear finished dimensions. Only .15 m
// partitions separate adjacent rooms (including the two stair mouths).
enum Type : int {
    STAIRWELL,
    LIVING_DINING,
    KITCHEN,
    POWDER_BATH,
    FOYER,
    MASTER_BEDROOM,
    BEDROOM_2,
    BATHROOM,
    UPPER_HALL,
    FLEX,
    UTILITY,
    CLOSET
};
struct Rect {
    double x{}, y{}, w{}, d{};
    constexpr bool operator==(const Rect &) const = default;
};
struct Room {
    int type{};
    double x{}, y{}, w{}, d{};
    int slot{-1}; // -1 for auxiliary rooms and secondary splits
    constexpr Rect rect() const { return {x, y, w, d}; }
};
struct Door {
    int a{}, b{};                         // a=-1 outside (ground) or terrace (upper); n points into b
    double x{}, y{}, nx{}, ny{}, width{}; // mid-wall; effective clear opening after jambs
};
struct VerticalCore {
    double x{}, y{}, nx{}, ny{};
}; // n toward both landings
struct Floor {
    Rect outer;
    std::vector<Room> rooms; // element 0 = clear stair shaft (both levels)
    std::vector<Door> doors; // element 0 = main/terrace, then rooted MST
    Rect landing;            // required clear area outside stair (2.4x1.2)
    int tree_cost{}, raw_active{}, activated{}, retyped{};
    double rms_m{};
};
struct House {
    std::array<Floor, 2> floor;
    Rect terrace;
    VerticalCore core;
};
struct Program {
    // Terrace and street face -Y; entry world X on 1F. Defaults symmetric.
    double w = 11.2, d = 9.35, upper_d = 7.2, entry_x = 0;
};
using Cond = std::array<float, 16>;
using Token = std::array<float, 14>;
Cond condition(Program);
House project_ground(Program, std::span<const float>);
void project_ground(Program, std::span<const float>, House &storage);
Cond upper_condition(const House &);
Token locked_slot(const House &); // full upstairs token, logits amplitude 3
void project_upper(House &, std::span<const float>);
bool valid(const House &);
} // namespace omg::home
