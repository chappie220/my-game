#pragma once

#include <filesystem>
#include <memory>

struct SDL_Window;

namespace omg {
struct Frame;

// Main-thread owner. The window must outlive the device.
class Device {
public:
    Device(SDL_Window* window, bool validation);
    ~Device();
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    bool draw(const Frame& frame);
    void resize();
    void captureNext(std::filesystem::path ppm);
    [[nodiscard]] double gpuMilliseconds() const;
    [[nodiscard]] static unsigned validationErrors();

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
