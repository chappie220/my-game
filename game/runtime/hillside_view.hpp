#pragma once

#include "engine/core/frame_clock.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/frame.hpp"
#include "game/hillside/motion.hpp"
#include "game/hillside/style.hpp"
#include "game/runtime/runtime.hpp"

namespace omg::hillside {
class View {
  public:
    explicit View(const RuntimeConfig &, bool assembled = false);
    View(const View &) = delete;
    View &operator=(const View &) = delete;

    void update(Frame &, const Window &, const FrameTiming &, float aspect);
    Motion &motion() { return motion_; }
    const SceneData &scene() const { return data_; }
    void appendTo(Frame &, const glm::mat4 &placement, bool inside);
  private:
    StylePack style_;
    SceneData data_;
    Motion motion_;
    std::shared_ptr<const Mesh> cube_, pane_;
    std::vector<Draw> opaque_, translucent_, outside_;
    std::vector<LocalLight> lights_;
    std::vector<LightVolume> volumes_;
    city::home::Intent intent_{};
    bool exterior_{};
    glm::vec3 eye_, aim_;
    float lens_{};
    void lighting();
    Frame appended_;
    void controls(const Window &, const FrameTiming &);
    void camera(Frame &, float, int, int) const;
    void doors(Frame &) const;
};
} // namespace omg::hillside
