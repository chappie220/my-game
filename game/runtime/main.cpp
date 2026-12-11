#include "engine/core/frame_clock.hpp"
#include "engine/logging/log.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/frame.hpp"
#include "engine/renderer/visibility.hpp"
#include "engine/resources/resource_store.hpp"
#include "engine/rhi/device.hpp"
#include "engine/scene/scene.hpp"
#include "engine/threading/task_system.hpp"
#include "game/runtime/profile.hpp"
#include "game/runtime/window_check.hpp"

#include <charconv>
#include <chrono>
#include <format>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace {
struct Config {
    unsigned frames{};
    bool triangle{}, validation{}, checkWindow{}, shadows{true};
    std::filesystem::path capture, profile;
};
Config parse(int argc, char **argv) {
    Config config;
    for (int i = 1; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--triangle")
            config.triangle = true;
        else if (arg == "--validation")
            config.validation = true;
        else if (arg == "--no-shadows")
            config.shadows = false;
        else if (arg == "--window-check")
            config.checkWindow = true;
        else if (arg == "--profile" && i + 1 < argc)
            config.profile = argv[++i];
        else if (arg == "--capture" && i + 1 < argc)
            config.capture = argv[++i];
        else if (arg == "--frames" && i + 1 < argc) {
            std::string_view value(argv[++i]);
            auto [end, err] = std::from_chars(value.begin(), value.end(), config.frames);
            if (err != std::errc{} || end != value.end() || !config.frames)
                throw std::invalid_argument("--frames requires a positive integer");
        } else
            throw std::invalid_argument("Unknown or incomplete option: " + std::string(arg));
    }
    return config;
}

void run(const Config &config) {
    using namespace omg;
    using Clock = std::chrono::steady_clock;
    Window window;
    log(LogLevel::info,
        std::format("SDL driver={} CPUs={} RAM={} MiB base={}", SDL_GetCurrentVideoDriver(),
                    SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM(), SDL_GetBasePath()));
    std::shared_ptr<const Mesh> prepared;
    TaskSystem workers(1);
    auto prepare = workers.submit([&prepared] { prepared = std::make_shared<Mesh>(referenceMesh()); });
    Device device(window.native(), config.validation);
    prepare.get();
    ResourceStore<std::shared_ptr<const Mesh>> meshes;
    const auto asset = meshes.emplace(std::move(prepared));
    const Mesh &mesh = **meshes.get(asset);
    Bounds bounds{mesh.vertices.front().position, mesh.vertices.front().position};
    for (const auto &vertex : mesh.vertices) {
        bounds.minimum = glm::min(bounds.minimum, vertex.position);
        bounds.maximum = glm::max(bounds.maximum, vertex.position);
    }
    Scene scene;
    auto camera = scene.createCamera({4, 3, 5}, {0, .6, 0});
    scene.entities().add<Velocity>(camera);
    Frame frame;
    frame.graph = makeSceneGraph(config.triangle);
    frame.shadows = config.shadows;
    FrameClock clock;
    std::optional<FrameProfile> profile;
    if (!config.profile.empty())
        profile.emplace(config.profile);
    std::optional<WindowCheck> check;
    if (config.checkWindow)
        check.emplace();
    if (!config.capture.empty())
        device.captureNext(config.capture);
    auto start = Clock::now(), previous = start;
    unsigned frames = 0;
    bool closing = false;
    while (!closing && (!config.frames || frames < config.frames)) {
        const auto beginUpdate = Clock::now();
        for (auto event : window.poll()) {
            if (check)
                check->observe(event);
            switch (event) {
            case WindowEvent::close:
                closing = true;
                break;
            case WindowEvent::resize:
            case WindowEvent::restore:
                device.resize();
                break;
            case WindowEvent::toggleScene:
                frame.graph = makeSceneGraph(!frame.triangle());
                break;
            default:
                break;
            }
        }
        if (closing)
            break;
        if (check)
            check->update(window, frames);
        const auto now = Clock::now();
        const auto delta = std::chrono::duration<double>(now - previous).count();
        previous = now;
        const auto [w, h] = window.pixels();
        if (!w || !h || (SDL_GetWindowFlags(window.native()) & SDL_WINDOW_MINIMIZED)) {
            SDL_Delay(16);
            continue;
        }
        const auto timing = clock.advance(delta);
        auto input = window.controls();
        auto &pose = scene.transform(camera);
        pose.rotation =
            glm::normalize(glm::angleAxis(-input.drag * .004f, glm::vec3(0, 1, 0)) * pose.rotation);
        const auto localVelocity = glm::vec3(input.sideways, 0, -input.forward);
        scene.entities().get<Velocity>(camera)->metersPerSecond =
            glm::dvec3(pose.rotation * localVelocity) * 2.0;
        for (unsigned tick = 0; tick < timing.fixedSteps; ++tick)
            scene.step(timing.fixedDelta);
        frame.eyeWorld = glm::vec3(pose.position);
        frame.viewProjection =
            scene.cameraViewProjection(camera, static_cast<float>(w) / static_cast<float>(h));
        frame.mesh = intersectsFrustum(bounds, frame.viewProjection) ? *meshes.get(asset) : nullptr;
        const auto beforeDraw = Clock::now();
        if (device.draw(frame)) {
            ++frames;
            if (profile)
                profile->record(frames, beginUpdate, beforeDraw, Clock::now(), device.gpuMilliseconds());
        } else
            SDL_Delay(2);
    }
    if (profile)
        profile->finish();
    if (check && !check->complete())
        throw std::runtime_error("Window check ended before close acknowledgement");
    const auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    log(LogLevel::info,
        std::format("Presented={} mean_wall_ms={:.3f} last_gpu_ms={:.3f} window_check={}", frames,
                    frames ? elapsed / frames : 0.0, device.gpuMilliseconds(),
                    check ? "passed" : "off"));
}
} // namespace
int main(int argc, char **argv) {
    try {
        run(parse(argc, argv));
        if (omg::Device::validationErrors())
            throw std::runtime_error("Vulkan validation reported errors");
        return 0;
    } catch (const std::exception &error) {
        omg::log(omg::LogLevel::error, error.what());
        return 1;
    }
}
