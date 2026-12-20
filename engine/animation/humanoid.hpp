#pragma once
#include "engine/animation/clip.hpp"
#include <array>
#include <memory>
#include <optional>
#include <string_view>

namespace omg::animation {
// OMG's canonical order. Skin indices never change when a source rig is replaced.
// Local TRS are offsets in the model's bind axes, not global skinning matrices.
constexpr unsigned jointCapacity = 45;
using LocalPose = std::array<Transform, jointCapacity>;
constexpr int parent(unsigned joint) {
    constexpr int body[]{-1, 0, 1, 0, 3, 0, 5, 6, 0, 8, 0, 10, 11};
    if (joint < 13)
        return body[joint];
    const unsigned wrist = joint < 29 ? 13 : 29;
    if (joint == wrist)
        return wrist == 13 ? 4 : 9;
    return int((joint - wrist) % 3 == 1 ? wrist : joint - 1);
}
enum class Action {
    idle,
    walk,
    jog,
    sprint,
    crouchIdle,
    crouchWalk,
    jump,
    fall,
    slide,
    mantle,
    vault,
    swimIdle,
    swim,
    dive,
    seated
};
std::optional<unsigned> jointIndex(std::string_view);
std::string_view name(Action);
void blend(LocalPose &, const LocalPose &, float weight);

// Shared immutable clips. Per-player scratch holds the largest source hierarchy.
class MotionBank {
  public:
    MotionBank(const std::filesystem::path &directory, const Library &target);
    float duration(Action) const;
    std::size_t workspace() const;
    LocalPose pose(Action, float phase, std::span<Transform> workspace) const;

  private:
    struct Data;
    std::shared_ptr<const Data> data_;
};
enum class State { ground, crouch, jump, fall, slide, mantle, vault, swim, dive, standing };
struct GraphConfig {
    float fadeSeconds = .16f;
    float walk = 1.35f, jog = 3.3f, sprint = 6.f, crouch = 1.25f, swim = 2.f;
};
struct BlendPoint {
    Action a, b;
    float weight, frequency, stance;
};
class MotionGraph {
  public:
    explicit MotionGraph(MotionBank, GraphConfig = {});
    BlendPoint point(State, float speed) const;
    const LocalPose &update(State, float speed, float seconds);
    void replace(MotionBank);
    float phase() const { return phase_; }
    float stance() const { return stance_; }

  private:
    MotionBank bank_;
    GraphConfig config_;
    std::vector<Transform> scratch_;
    std::optional<State> state_;
    LocalPose previous_, output_;
    float elapsed_{}, phase_{}, stance_{};
};
} // namespace omg::animation
