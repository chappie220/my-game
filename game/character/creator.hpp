#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace omg::character {
enum class Category : unsigned { face, features, hair_skin, body_style, count };
// Serialized in this order by OMG-XIANGZHOU-2.
enum class Field : unsigned {
    face_width, jaw, chin, cheekbones, brow_ridge,
    eye_spacing, eye_shape, eye_color, eyebrows, nose_bridge, nose_width, lip_fullness, mouth_width,
    hair, hair_color, facial_hair, skin,
    height, build, shoulders, top, trousers, count
};
struct Profile {
    std::array<int, static_cast<unsigned>(Field::count)> values{};
    bool operator==(const Profile&) const = default;
};
const char* category_label(Category) noexcept;
Category category(Field) noexcept;
const char* label(Field) noexcept;
int minimum(Field) noexcept;
int maximum(Field) noexcept;
std::string value_label(Field, int value);
void adjust(Profile&, Field, int delta) noexcept;
bool valid(const Profile&) noexcept;
Profile randomize(std::uint64_t seed) noexcept;

struct Pose { float gait_phase{}, gait_weight{}; bool seated{}; };
enum class MaterialGroup : std::uint8_t { skin, eyes, hair, cloth, leather };
struct Vertex {
    std::array<float,3> position, normal, color;
    MaterialGroup material{MaterialGroup::skin};
    // Metric surface coordinates, except iris radii for eyes and flow for hair.
    std::array<float,2> uv{};
    std::array<float,3> tangent{1,0,0};
    float surface_param{};
};
struct Mesh { std::vector<Vertex> vertices; std::vector<std::uint32_t> indices; };
Mesh mesh(const Profile&, Pose = {});
}
