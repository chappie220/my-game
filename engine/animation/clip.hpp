#pragma once

#include <filesystem>
#include <glm/gtc/quaternion.hpp>
#include <span>
#include <string>
#include <vector>

namespace omg::animation {
struct Transform {
    glm::vec3 translation{};
    glm::quat rotation{1,0,0,0};
    glm::vec3 scale{1};
    bool operator==(const Transform&) const = default;
};
struct Node {
    std::string name;
    int parent{-1};
    Transform rest;
};
enum class Path { translation, rotation, scale };
enum class Interpolation { step, linear, cubicSpline };
struct Channel {
    unsigned node;
    Path path;
    Interpolation interpolation;
    std::vector<float> times;
    // File order XYZW. Cubic splines store incoming tangent, value, outgoing tangent.
    std::vector<glm::vec4> values;
};
struct Clip {
    std::string name;
    float duration{};
    std::vector<Channel> channels;
};
struct Library {
    std::vector<Node> nodes;
    std::vector<unsigned> order; // node indices, parents before children
    std::vector<unsigned> joints;
    std::vector<glm::mat4> inverseBindMatrices;
    std::vector<Clip> clips;
};

// Animation-only GLB import. Mesh and skin are optional.
Library loadLibrary(const std::filesystem::path& path);

// Sample into a local pose initialized from the library's rest transforms.
// Each channel holds its endpoint value outside its own time interval.
void sample(const Clip&, float seconds, std::span<Transform> pose);
namespace detail {
// MotionBank establishes the remapped target range at bind time.
void sampleBound(const Clip&, float seconds, std::span<Transform> pose);
}
} // namespace omg::animation
