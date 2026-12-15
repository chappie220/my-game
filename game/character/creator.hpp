#pragma once
#include <array>
#include <cstdint>
#include <vector>
namespace omg::character {
enum class Field : unsigned { face_width, jaw, nose, eye_spacing, eye_shape, height, build, hair, skin, top, trousers, hair_color, count };
struct Profile {
    std::array<int, static_cast<unsigned>(Field::count)> values{};
    bool operator==(const Profile&) const = default;
};
const char* label(Field) noexcept;
int maximum(Field) noexcept;
void adjust(Profile&, Field, int delta) noexcept;
bool valid(const Profile&) noexcept;
Profile randomize(std::uint64_t seed) noexcept;
struct Pose { float gait_phase{}, gait_weight{}; bool seated{}; };
struct Vertex { std::array<float,3> position, normal, color; };
struct Mesh { std::vector<Vertex> vertices; std::vector<std::uint32_t> indices; };
Mesh mesh(const Profile&, Pose = {});
}
