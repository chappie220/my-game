#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace omg::hillside {
// The prototype coordinate system is metres, horizontal X/Y and vertical Z.
// Positive-front asset local directions are expressed in this same XY plane.
struct Point { double x{}, y{}, z{}; };
struct Box {
    Point center, half;
    double yaw{}; // Radians, about Z.
    std::string material;
    bool solid{}, walkable{};
    double pitch{}; // Tilt about local X before yaw (e.g. stair rails).
};
struct Triangle {
    std::array<Point, 3> p, normal;
    std::uint32_t source{};
};
enum class DoorKind { Entry, Interior, Terrace };
struct Portal {
    Point center; // Centre of doorway on floor plane.
    Point inward; // Cardinal inward (or into B for an interior door).
    double width{}, height{};
    DoorKind kind{};
    int level{};
};
struct Room {
    Point center, half;
    int role{}, level{};
    std::uint32_t id{};
};
struct Prop {
    Box box;
    std::string asset;
    int level{};
    std::uint32_t room{};
};
struct SceneData {
    std::uint64_t seed{};
    std::vector<Box> shell;
    std::vector<Box> walkSurfaces; // Additional semantic supports if needed.
    std::vector<Triangle> terrain;
    std::vector<Prop> props;
    std::vector<Room> rooms;
    std::vector<Portal> portals;
    Point stair, stairDirection, terrace, terraceHalf, entry, entryDirection;
    Point lowerOuterHalf, upperOuterCenter, upperOuterHalf;
    std::function<double(double,double)> terrainHeight;
};
SceneData generate(std::uint64_t seed, const std::filesystem::path &weights);
SceneData generateLayout(std::uint64_t seed, const std::filesystem::path &weights);
}
