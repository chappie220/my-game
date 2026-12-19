#include "game/runtime/planet_surface.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/renderer/render_world.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <iostream>
#include <utility>

namespace omg::planet {
namespace {
namespace p = physics;
namespace c = character;
using D = glm::dvec3;
using Status = p::CharacterStepStatus;
bool coast(std::string_view name) { return name == "swim" || name == "wade" || name == "dive"; }
} // namespace

SurfaceSite replaySite(std::string_view name) {
    if (coast(name)) {
        const D shore{.781598263005491, -.083908587027065, -.618112857243660};
        const auto basis = Tangent::at(shore).axes;
        return {unitDirection(6371000. * shore + 1.8 * (basis[0]*std::sin(.9) + basis[1]*std::cos(.9))), .9};
    }
    if (name == "hill" || name == "arm")
        return {{-.782288991768762, -.163092245193329, .601186204861034}, 3.05246};
    return {unitDirection({-.2035210376, .3498218489, .9144418305}), 0.};
}

PlanetSurface::PlanetSurface(const Definition &def, const TileStream &stream, const Hit &ground,
                             D facing, const RuntimeConfig &config, c::Profile profile, bool third, double pitch)
    : config_(config), sim_(def, stream, ground, facing), profile_(profile), model_(config.characterAsset),
      driver_(model_.legs(profile_)), camera_({.length = 4.15}), third_(third), pitch_(pitch) {}

void PlanetSurface::tick() {
    status_ = sim_.step(input_);
    if (status_ == Status::advanced) {
        input_.jump = false;
        input_.climb = false;
    }
}

void PlanetSurface::present(double alpha, double elapsed) {
    auto lease = std::get<p::CharacterExchange::Lease>(sim_.acquire());
    const auto &snapshot = lease.snapshot();
    const auto scene = sim_.view();
    const auto mode = third_ ? c::Perspective::third : c::Perspective::first;
    cameraView_ = camera_.update(snapshot, scene, alpha, elapsed, {input_.yaw, pitch_, mode});
    animation_ = driver_.update(snapshot, scene, alpha, elapsed);
    sample_ = snapshot.sample(alpha);
    const auto bodies = sim_.world().snapshot();
    count_ = bodies.bodies.size();
    bodies.interpolate(alpha, std::span(cargo_).first(count_));
    for (std::size_t i = 0; i < count_; ++i)
        indices_[i] = unsigned(bodies.bodies[i].id - 1);
}

// Replay ordinary inputs on a settled active cover. Only the requested
// terminal frame is submitted to the GPU, independent of loading latency.
void PlanetSurface::replayInputs(std::string_view name) {
    const bool hill = name == "hill", arm = name == "arm";
    const unsigned ticks = name == "wade" ? 89 : name == "swim" ? 302 : name == "dive" ? 356 :
                           name == "push" ? 164 : name == "jump" ? 111 : name == "mantle" ? 139 :
                           hill ? 50 : arm ? 32 : 90;
    pitch_ = arm ? .055 : hill ? -.27 : coast(name) ? -.14 : -.18;
    const auto start = sim_.current().foot;
    const auto bodies = sim_.world().snapshot().bodies;
    const auto box = bodies.empty() ? std::optional<D>{} : bodies.front().current.center;
    for (unsigned n = 0; n < ticks; ++n) {
        if (hill && n == 0)
            input_.yaw = {1, 1.21};
        if ((name == "jump" || name == "crouch") && n == 0)
            input_.yaw = {1, -1.5};
        input_.forward = float(hill || coast(name) || (name == "push" && n >= 90) ||
                               (name == "mantle" && n >= 90 && n < 108));
        input_.crouch = name == "crouch" || (name == "dive" && n > 305);
        input_.jump = name == "jump" && n == 94;
        input_.climb = name == "mantle" && n == 118;
        tick();
        if (status_ != Status::advanced)
            throw std::runtime_error(std::format("surface replay {} stalled at tick {} status {}", name, n, int(status_)));
        if (n + 1 == ticks) {
            if (name == "push" || name == "before" || name == "mantle")
                input_.yaw = {2, .79};
            if (coast(name)) input_.yaw = {2, -.72};
        }
        present(1., 1./60.);
    }
    std::clog << std::format("[PlanetCharacter] {} ticks={} state={} distance={:.3f} arm={:.4f} pushes={} box_m={:.4f} ik={:.2f},{:.2f}\n",
        name, ticks, label(), glm::distance(start, sim_.current().foot), cameraView_.arm, sim_.pushes(),
        box ? glm::distance(*box, cargo_[0].center) : 0., animation_.feet[0].weight, animation_.feet[1].weight);
}

void PlanetSurface::update(const TileStream &stream, const InputState &keys, const FrameTiming &time) {
    sim_.sync(stream);
    if (!config_.surfaceReplay.empty()) {
        if (!sim_.committed().tick)
            replayInputs(config_.surfaceReplay);
        return;
    }
    const auto down = [&](Key k) { return keys.button(k).down; };
    const auto move = keys.mouseMotion();
    const double dt = time.elapsed;
    const double yaw = -.003 * move.x + 1.8 * dt * (int(down(Key::left)) - int(down(Key::right)));
    pitch_ = std::clamp(pitch_ - .003 * move.y + 1.5 * dt * (int(down(Key::up)) - int(down(Key::down))),
                        -glm::radians(85.), glm::radians(85.));
    if (yaw != 0.)
        input_.yaw = {input_.yaw.sequence + 1, input_.yaw.radians + yaw};
    if (keys.button(Key::v).pressed)
        third_ = !third_;
    input_.forward = float(down(Key::w)) - float(down(Key::s));
    input_.right = float(down(Key::d)) - float(down(Key::a));
    input_.sprint = down(Key::leftShift);
    input_.crouch = down(Key::leftCtrl);
    input_.ascend = down(Key::space);
    input_.jump |= keys.button(Key::space).pressed;
    input_.climb |= keys.button(Key::f).pressed;
    for (unsigned i = 0; i < time.fixedSteps; ++i) {
        tick();
        if (status_ != Status::advanced)
            break;
    }
    present(time.alpha, dt);
}

std::string_view PlanetSurface::label() const {
    if (status_ == Status::waitingForCoverage) return "STREAMING";
    if (status_ != Status::advanced) return "BLOCKED";
    using enum p::LocomotionState;
    switch (sim_.committed().state) {
    case Grounded:
        if (pose().stance == p::Stance::crouching) return "CROUCH";
        return input_.sprint && animation_.speed > 0 ? "SPRINT" : "GROUNDED";
    case Sliding: return "SLIDING";
    case Airborne: return "AIRBORNE";
    case Mantle: return "MANTLE";
    case Vault: return "VAULT";
    case Wading: return "WADING";
    case Swimming: return "SWIMMING";
    case Underwater: return "UNDERWATER";
    }
    std::unreachable();
}

void PlanetSurface::draw(Frame &frame, unsigned width, unsigned height) {
    for (std::size_t i = 0; i < count_; ++i)
        drawCargo(frame, indices_[i], cargo_[i], cameraView_.eye);
    if (cameraView_.arm > .65) {
        if (skinned_ != animation_.pose) {
            meshes_ = xiangzhou::avatar(model_, profile_, animation_.pose);
            skinned_ = animation_.pose;
        }
        const glm::mat4 model{{glm::cross(sample_.forward, sample_.up), 0}, {sample_.forward, 0},
                              {sample_.up, 0}, {relativeFloat(sample_.foot, cameraView_.eye), 1}};
        for (const auto &part : meshes_.parts) {
            const auto first = frame.draws.size();
            submitInstance(frame, {part.mesh, {}}, model, {&part.material, 1});
            if (!part.strands) continue;
            const auto end = frame.draws.size();
            for (auto i = first; i < end; ++i) {
                auto fringe = frame.draws[i];
                fringe.strandFringe = true;
                fringe.castsShadow = false;
                frame.draws.push_back(std::move(fringe));
            }
        }
    }
    if (config_.hideHud) return;
    if (label_ != label() || third_ != hudThird_ || width != hudWidth_ || height != hudHeight_) {
        hud_ = surfaceHud(label(), third_, width, height);
        label_ = label();
        hudThird_ = third_;
        hudWidth_ = width;
        hudHeight_ = height;
    }
    frame.overlay = hud_;
}
} // namespace omg::planet
