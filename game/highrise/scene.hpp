#pragma once
#include "game/hillside/scene.hpp"

namespace omg::highrise {
using hillside::Point;
using hillside::Box;
using hillside::Prop;
using hillside::Room;
enum class Mode { Apartment, Office };
enum class Kind { Entrance, Fire, Apartment, Interior, Office };
struct Portal {
    Point center, inward;  // centre on floor; normal from public to private
    double width{}, height{};
    Kind kind{};
    int level{};
    int unit{-1};
    int from{-1}, to{-1}; // room indices; -1 = street
};
enum Role { Lobby=100, Corridor, Stairwell, OfficeOpen, Meeting, Pantry, Lounge };
struct ElevatorStairCore {
    Point stair; // 2.4 x 3.2 clear opening, stairs head +Y, return -Y
    std::array<Point,2> lifts; // front face of closed lift doors, central button to right (+X)
    Point half; // envelope
};
struct Unit {
    int level{}, id{};
    std::uint64_t seed{};
    std::size_t portal{}; // index into portals
    Point center, half;   // centre on floor
    std::vector<std::uint32_t> rooms;
};
enum class WallKind { SolidInterior, InteriorGlazing, GlassCurtain, SolidExterior };
struct WallSegment {
    bool axisX; // true: tangent X, fixed Y
    double plane, lo, hi, thickness;
    int level;
    WallKind kind;
    bool no_tall_wall_furniture;
};
inline constexpr double tallFurnitureHeight = 1.50;
inline constexpr double curtainClearance = .60;
struct Retail {
    bool convenience{};
    std::size_t portal{}; // shop street leaf, never #0, which is residential
    int room{-1};
    Point offset; // canonical shop origin in building metres
    std::vector<Box> reserve; // waiting zones, aisles, and storefront sightline
    std::vector<Point> reach; // thresholds and individual functional targets
};
struct Scene {
    Mode mode{};
    bool mixedUse{};
    int shopFrontage{-1}; // -1 = tower; otherwise a one-floor storefront, quarter turns from south
    int floors{};
    std::uint64_t seed{};
    std::vector<Box> shell; // walkable supports included; glazing == "glazing"
    std::vector<int> shellLevel;
    std::vector<bool> facade;
    std::vector<WallSegment> walls; // placement policy, independent of the mullion mesh
    std::vector<Prop> props;
    std::vector<Room> rooms; // id == index
    std::vector<Retail> retail;
    std::vector<Portal> portals; // index 0: double glass entrance, total width
    std::vector<Unit> units; // all units on standard levels, apartment or office
    std::vector<ElevatorStairCore> cores; // indexed by level
    std::vector<Point> lights;
    Point entry;
    std::size_t callsA{}, callsB{}, callsCommercial{};
};
constexpr double altitude(int level) { return level ? 3.78 + (level-1)*3.05 : 0.; }
constexpr double height(int level) { return level ? 3.05 : 3.78; }
constexpr double altitude(const Scene &s,int level) {
    return s.mixedUse && level ? 3.60 + (level-1)*2.97 : altitude(level);
}
constexpr double height(const Scene &s,int level) {
    return s.mixedUse ? (level ? 2.97 : 3.60) : height(level);
}
// assets is the common parent directory of hillside/ and highrise/.
Scene generate(Mode mode, int floors, std::uint64_t seed, const std::filesystem::path &assets, const std::filesystem::path &commercialWeights = {}, bool mixedUse = false);
} // namespace omg::highrise
