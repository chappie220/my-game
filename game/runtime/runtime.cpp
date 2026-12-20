#include "engine/hillside/model/resident_models.hpp"
#include "game/runtime/runtime.hpp"
#include "game/industrial/view.hpp"
#include "engine/core/application.hpp"
#include "engine/core/event_dispatcher.hpp"
#include "engine/logging/log.hpp"
#include "engine/memory/counting_resource.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/frame.hpp"
#include "engine/renderer/reference_scene.hpp"
#include "engine/resources/resource_manager.hpp"
#include "engine/rhi/device.hpp"
#include "engine/scene/scene.hpp"
#include "game/runtime/planet_session.hpp"
#include "game/runtime/hillside_view.hpp"
#include "game/runtime/highrise_view.hpp"
#include "game/runtime/settlement_view.hpp"
#include "game/runtime/walkable_view.hpp"
#include "game/runtime/profile.hpp"
#include "game/runtime/window_check.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <thread>
#ifdef OMG_TRACY
#include <tracy/Tracy.hpp>
#endif
#include <optional>

namespace omg {
namespace {
using Clock = Application::Clock;

// Declaration order establishes the lifetime of every borrowed service, also
// when constructing the device or loading the first scene fails.
struct Services {
  explicit Services(const RuntimeConfig &c)
      : window(c.width, c.height, c.sequence.empty(), c.headless), workers(
            c.planet ? std::clamp(std::thread::hardware_concurrency() / 2, 2u, 6u)
                   : 2u),
        device(window.native(), c.validation,
               c.headless ? Presentation::Offscreen : Presentation::Window) {}
  ~Services() { workers.shutdown(); }
  Window window;
  CountingResource memory;
  TaskSystem workers;
  ResourceManager resources{workers, &memory};
  Device device;
  SceneManager scenes;
  Frame frame;
  EventDispatcher<WindowEvent> windowEvents;
};

class Runtime final : public ApplicationHooks {
public:
  explicit Runtime(const RuntimeConfig &config) : config_(config) {}
  void initialize() override {
    services_.emplace(config_);
    subscription_.emplace(
        services_->windowEvents.subscribe(this, [this](WindowEvent event) {
          if (check_)
            check_->observe(event);
          if (event == WindowEvent::close)
            closing_ = true;
          if (event == WindowEvent::resize || event == WindowEvent::restore)
            services_->device.resize();
          if (!industrial_ && !planet_ && !city_ && !house_ && !highrise_ && !walkable_ && event == WindowEvent::toggleScene)
            services_->frame.setTriangle(!services_->frame.triangle());
        }));
  }
  void startup() override {
    auto &s = *services_;
    s.scenes.create();
    Scene &scene = *s.scenes.active();
    if (config_.industrialCity)
      industrial_.emplace(config_);
    else if (config_.hillsideHouse)
      house_.emplace(config_);
    else if (config_.highrise || config_.shop || config_.mixedUse)
      highrise_.emplace(config_);
    else if (config_.settlement == "walkable" || config_.xiangzhouPlay)
      walkable_.emplace(config_);
    else if (!config_.settlement.empty())
      city_.emplace(config_,s.resources,scene);
    else if (config_.planet)
      planet_.emplace(config_, s.resources, scene, s.workers);
    else {
      const auto center =
          config_.farOrigin ? glm::dvec3(1.e9, -2.e9, 3.e9) : glm::dvec3{};
      camera_ = fixture_.load(scene, s.resources, center, config_.objects,
                              config_.lights, config_.visibilityTest);
      if (config_.moveCamera)
        scene.transform(camera_).position.x += .85;
      scene.entities().add<Velocity>(camera_);
      if (config_.orthographic)
        scene.entities().get<Camera>(camera_)->mode = Projection::Orthographic;
      s.frame.setTriangle(config_.triangle);
    }
    if (!config_.sequence.empty() && !std::filesystem::create_directories(config_.sequence))
      throw std::runtime_error("cannot create sequence directory");
    if (industrial_ || house_ || highrise_ || walkable_ || config_.cityView == "walk")
      s.frame.setDepthPost(true);
    if (!config_.graph.empty()) {
      std::ofstream out(config_.graph);
      out << s.frame.graph().dot();
      out.close();
      if (!out)
        throw std::runtime_error("cannot export render graph");
    }
    s.frame.shadows = config_.shadows;
    if (!config_.profile.empty())
      profile_.emplace(config_.profile);
    if (config_.checkWindow)
      check_.emplace();
    if (!planet_ && !city_ && !config_.capture.empty())
      s.device.captureNext(config_.capture);
    start_ = Clock::now();
  }
  FrameAction poll() override {
    auto &s = *services_;
    beginUpdate_ = Clock::now();
    for (auto event : s.window.poll())
      s.windowEvents.post(event);
    s.windowEvents.dispatch();
    s.resources.dispatchEvents();
    s.scenes.events().dispatch();
    if (closing_ || (config_.frames && frames_ >= config_.frames)) {
      if (industrial_) industrial_->finish();
      if (planet_)
        planet_->finish();
      if (city_)
        city_->finish();
      if (profile_)
        profile_->finish();
      if (check_ && !check_->complete())
        throw std::runtime_error(
            "Window check ended before close acknowledgement");
      const double elapsed =
          std::chrono::duration<double, std::milli>(Clock::now() - start_)
              .count();
      log(LogLevel::info,
          std::format("{}={} mean_wall_ms={:.3f} last_gpu_ms={:.3f} "
                      "window_check={}",
                      config_.headless ? "Rendered" : "Presented", frames_,
                      frames_ ? elapsed / frames_ : 0.,
                      s.device.gpuMilliseconds(), check_ ? "passed" : "off"));
      return FrameAction::quit;
    }
    if (check_)
      check_->update(s.window, frames_);
    const auto [w, h] = s.window.pixels();
    if (w <= 0 || h <= 0 || s.window.minimized())
      return FrameAction::suspend;
    aspect_ = static_cast<float>(w) / static_cast<float>(h);
    return FrameAction::render;
  }
  void update(const FrameTiming &timing) override {
    auto &s = *services_;
    Scene &scene = *s.scenes.active();
#ifdef OMG_TRACY
    ZoneScopedN("Simulation and visibility");
#endif
    if (industrial_) {
      industrial_->update(s.frame,s.window,timing,aspect_,frames_);
      return;
    }
    if (walkable_) {
      walkable_->update(s.frame,s.window,timing,aspect_,frames_);
      return;
    }
    if (highrise_) {
      highrise_->update(s.frame,s.window,timing,aspect_);
      return;
    }
    if (house_) {
      house_->update(s.frame, s.window, timing, aspect_);
      return;
    }
    if(city_){
      city_->update(s.frame,scene,s.window,timing,aspect_,frames_);
      const unsigned captureFrame = config_.cityView == "walk" && config_.route != "fixed"
                                      ? config_.frames-1 : 0u;
      if(city_->ready() && frames_ == captureFrame && !config_.capture.empty())
        s.device.captureNext(config_.capture);
      return;
    }
    if (planet_) {
      planet_->update(s.frame, scene, s.window, timing, frames_);
      // A bounded settlement tour captures its final requested destination.
      // Other scenes keep their first ready frame capture convention.
      const auto captureFrame = (config_.route == "settlements" || config_.route == "unified-handoff" ||
                                 config_.site == "highway_surface_walk") && config_.frames
                                    ? config_.frames - 1
                                    : 0u;
      if (planet_->ready() && frames_ == captureFrame && !config_.capture.empty())
        s.device.captureNext(config_.capture);
      return;
    }
    auto input = s.window.controls();
    auto &pose = scene.transform(camera_);
    pose.rotation =
        glm::normalize(glm::angleAxis(-input.drag * .004f, glm::vec3(0, 1, 0)) *
                       pose.rotation);
    const auto direction =
        pose.rotation * glm::vec3(input.sideways, 0, -input.forward);
    scene.entities().get<Velocity>(camera_)->metersPerSecond =
        glm::dvec3(direction) * 2.0;
    for (unsigned tick = 0; tick < timing.fixedSteps; ++tick)
      scene.step(timing.fixedDelta);
    fixture_.extract(s.frame, scene, camera_, aspect_, config_.materialTest,
                     config_.stressResources);
  }
  void render() override {
    auto &s = *services_;
    // No desktop needs refreshing while an offscreen survey is pending.
    // Keep polling events and workers. Submit partial scenes and prefetches
    // as usual so uploads are still spread over the loading frames.
    if (config_.headless && city_ && !frames_ && !city_->ready() &&
        s.frame.draws.empty() && s.frame.residentMeshes.empty()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      return;
    }
#ifdef OMG_TRACY
    ZoneScopedN("Record, submit and present");
#endif
    if (!config_.sequence.empty() && (!planet_ || planet_->ready()) &&
        (!city_ || frames_ || city_->ready()))
      s.device.captureNext(config_.sequence / std::format("{:05}.ppm", frames_));
    const auto beforeDraw = Clock::now();
    if (s.device.draw(s.frame)) {
      if (planet_) {
        planet_->submitted(s.device.stats(), s.frame, frames_,
                           std::chrono::duration<double, std::milli>(
                               Clock::now() - beginUpdate_)
                               .count());
        if (!planet_->ready())
          return;
      }
      if (city_ && !frames_) {
        auto now = Clock::now();
        using Ms = std::chrono::duration<double, std::milli>;
        peakLoadMs_ = std::max(peakLoadMs_, Ms(now - beginUpdate_).count());
        uploadMs_ += s.device.stats().uploadMs;
        ++startupFrames_;
        if (!city_->ready())
          return;
        log(LogLevel::info,
            std::format("Settlement startup_ms={:.3f} peak_frame_ms={:.3f} "
                        "upload_ms={:.3f} submissions={}",
                        Ms(now - start_).count(), peakLoadMs_, uploadMs_, startupFrames_));
      }
      if (walkable_ && config_.headless) {
        const auto stats=s.device.stats();
        log(LogLevel::info,std::format("Walkable {} frame={} draws={} submitted_items={} mesh_bytes={} gpu_ms={:.3f}",
           OMG_RHI_NAME,frames_,stats.draws,s.frame.draws.size(),stats.meshBytes,stats.gpuMs));
      }
      ++frames_;
#ifdef OMG_TRACY
      FrameMark;
#endif
      if (profile_)
        profile_->record(frames_, beginUpdate_, beforeDraw, Clock::now(),
                         s.device.stats());
    } else {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  }
  void shutdown() noexcept override {
    subscription_.reset();
    industrial_.reset();
    walkable_.reset();
    highrise_.reset();
    house_.reset();
    city_.reset();
    planet_.reset();
    services_.reset();
  }

private:
  const RuntimeConfig &config_;
  std::optional<Services> services_;
  std::optional<EventDispatcher<WindowEvent>::Subscription> subscription_;
  std::optional<WindowCheck> check_;
  std::optional<FrameProfile> profile_;
  std::optional<industrial::View> industrial_;
  std::optional<planet::Session> planet_;
  std::optional<city::SettlementView> city_;
  std::optional<settlement::walkable::View> walkable_;
  std::optional<hillside::View> house_;
  std::optional<highrise::View> highrise_;
  ReferenceScene fixture_;
  Entity camera_{};
  Clock::time_point start_, beginUpdate_;
  float aspect_{1};
  unsigned frames_{}, startupFrames_{};
  double peakLoadMs_{}, uploadMs_{};
  bool closing_{};
};
} // namespace

void runRuntime(const RuntimeConfig &config) {
  dit::EffortScope effort(config.aiEffort);
  if (config.hillsideHouse || config.highrise || config.shop || config.mixedUse || config.settlement=="walkable" || config.xiangzhouPlay || config.planetPlay) {
    const auto tier=dit::profile(config.aiEffort);
    log(LogLevel::info, std::format("Layout effort={} steps={} integrator={} candidates={}",
        dit::effort_names[static_cast<std::size_t>(config.aiEffort)],tier.steps,
        tier.heun ? "Heun" : "Euler",tier.candidates));
  }
  Runtime runtime(config);
  Application application(runtime);
  application.time().setTimeScale(config.timeScale);
  application.time().setPaused(config.paused);
  application.setFrameLimit(config.fps);
  application.run();
}
} // namespace omg
