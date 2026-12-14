#pragma once

#include "engine/core/frame_clock.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/frame.hpp"
#include "game/runtime/runtime.hpp"
#include <memory>

namespace omg::settlement::walkable {
class View {
public:
    explicit View(const RuntimeConfig&);
    ~View();
    View(const View&)=delete;
    View& operator=(const View&)=delete;
    void update(Frame&,const Window&,const FrameTiming&,float aspect,unsigned frameIndex);
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
