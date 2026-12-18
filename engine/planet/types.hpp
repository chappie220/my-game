#pragma once
#include "engine/renderer/mesh.hpp"
#include "engine/diffusion/dit.hpp"
#include <compare>
#include <cstdint>
#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <vector>

namespace omg::planet {
struct MacroOptions {
    std::uint32_t tier{}, revision{}; // 0 off; 1..5 correspond to the effort tiers
    std::uint64_t model{};
    bool operator==(const MacroOptions&) const = default;
};
struct MacroField;
struct Definition {
    uint64_t id{1}, seed{74821};
    unsigned generator{1}, topology{1};
    double radius{6371000.};
    dit::Effort effort{dit::Effort::High};
    MacroOptions macro{};
    std::shared_ptr<const MacroField> field{};

    void validate() const;
    std::string key() const;
};
struct Tile {
    unsigned face{}, level{}, x{}, y{};
    auto operator<=>(const Tile &) const = default;
    void validate() const;
    std::string key() const;
};
enum Edge : unsigned { Left = 1, Right = 2, Bottom = 4, Top = 8 };
struct Patch {
    Tile tile;
    unsigned stitch{};
    auto operator<=>(const Patch &) const = default;
};
constexpr unsigned cells = 16;
glm::dvec3 direction(Tile, unsigned i = 8, unsigned j = 8);
Tile locate(glm::dvec3 direction, unsigned level);
Tile neighbor(Tile, Edge);
struct View {
    glm::dvec3 eye, forward;
    double fov{1.}, pixels{640}, speed{}, surfaceHeight{};
    unsigned maxLevel{19}, budget{450};
    double tolerance{4.}, leadSeconds{.25};
};
struct Request {
    Patch patch;
    double priority{}, error{};
};
std::vector<Request> select(const Definition &, const View &);
struct Surface {
    double height{};
    glm::dvec3 normal{};
    glm::vec3 color{};
    float rock{}, soil{}, sand{}, snow{}, ice{}, gravel{}, water{}, vegetation{}, incision{};
    float moistureResidual{};
    float macroSuitability{-1.f};
};
Surface sample(const Definition &, glm::dvec3 direction);
struct Terrain {
    Patch patch;
    glm::dvec3 origin;
    Mesh mesh;
    uint64_t checksum{};
    double generationMs{}, meshMs{}, collisionMs{};
    std::vector<glm::dvec3> collision;
};
using Lease = std::shared_ptr<const Terrain>;
Terrain generate(const Definition &, Patch);
struct Hit {
    glm::dvec3 position, normal;
    double distance{};
};
} // namespace omg::planet
