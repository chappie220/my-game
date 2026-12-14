#pragma once

#include "engine/core/frame_clock.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/frame.hpp"
#include "game/highrise/motion.hpp"
#include "game/runtime/runtime.hpp"

namespace omg::highrise {
class View {
public:
    explicit View(const RuntimeConfig &);
    View(const View &) = delete;
    View &operator=(const View &) = delete;
    void update(Frame &, const Window &, const FrameTiming &, float aspect);
private:
    struct Batch {
        Draw draw;
        int floor, room;
        bool facade;
    };
    Scene scene_;
    Motion motion_;
    bool residentAccess_{true};
    std::vector<Batch> opaque_, glass_;
    std::shared_ptr<const Mesh> cube_;
    std::vector<LocalLight> lights_;
    std::vector<int> lightFloors_;
    std::vector<unsigned char> visibleRooms_;
    city::home::Intent intent_{};
    glm::vec3 eye_{}, aim_{};
    bool exterior_{}, street_{}, firstFrame_{true};
    void controls(const Window &, const FrameTiming &);
    void camera(Frame &, float, int, int) const;
    void visibility();
    void render(Frame &);
};
}
