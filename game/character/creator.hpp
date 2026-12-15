#pragma once
#include "engine/renderer/material.hpp"
#include "engine/renderer/mesh.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace omg::character {
enum class Category : unsigned { face, features, hair_skin, body_style, count };
// OMG-XIANGZHOU-3 preserves the v2 prefix through trousers.
// Gender runs from feminine to masculine, with zero neutral. Age zero is a young adult.
enum class Field : unsigned {
    face_width, jaw, chin, cheekbones, brow_ridge,
    eye_spacing, eye_shape, eye_color, eyebrows, nose_bridge, nose_width, lip_fullness, mouth_width,
    hair, hair_color, facial_hair, skin,
    height, build, shoulders, top, trousers, gender, age, count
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
struct Part {
    omg::Mesh mesh;
    omg::Material material;
    std::string group;
    unsigned surfaceTag;
};
std::array<float,3> tint(Field, int value);
std::vector<Part> mesh(const Profile&, Pose = {});
} // namespace omg::character
