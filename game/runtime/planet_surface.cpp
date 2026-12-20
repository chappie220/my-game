#include "game/runtime/planet_surface.hpp"
#include "game/runtime/planet_water.hpp"
#include "engine/planet/coordinates.hpp"

#include <algorithm>
#include <chrono>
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
bool paceReplay(std::string_view name) { return name == "walk" || name == "walk_slow" || name == "jog" || name == "sprint"; }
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
                             D facing, const RuntimeConfig &config, c::Profile profile, bool third, double pitch, bool arriving, RoadCover roads, LandingCargo cargo)
    : config_(config), sim_(def, stream, ground, facing, roads, cargo), profile_(profile), model_(config.characterAsset),
      driver_(model_.legs(profile_), model_.motions()), camera_({.length = 4.15}), third_(third), arriving_(arriving), pitch_(pitch), definition_(def) {
    input_.paceSpeed = animation::GraphConfig{}.walk;
    // Appearance is fixed for the lifetime of this surface session.
    for (auto &part : model_.bind(profile_)) {
        const bool strands = part.surfaceTag == 6 && part.material.alphaCutoff > 0.f;
        body_.push_back({std::make_shared<const Mesh>(std::move(part.mesh)), std::move(part.material), strands});
        ++work_.meshBuilds;
    }
}

void PlanetSurface::adjustPace(float wheel) {
    if (!std::isfinite(wheel))
        throw std::invalid_argument("invalid surface wheel delta");
    // Keep fractional high-resolution input. Fixed ticks consume the target,
    // never the wheel event, even when a frame schedules multiple ticks.
    input_.paceSpeed = std::clamp(input_.paceSpeed + .25f * wheel,
                                  p::LocomotionInput::minPace, p::LocomotionInput::maxPace);
}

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
    const auto mode = third_ && !arriving_ && !ascent_ ? c::Perspective::third : c::Perspective::first;
    // Keep the pace replay at one viewing angle throughout a capture sequence.
    // The camera offset is never consumed by the movement controller.
    auto look = input_.yaw;
    if (!config_.sequence.empty() && config_.surfaceReplay == "jump")
        look = {2, -.47};
    else if (!config_.sequence.empty() && paceReplay(config_.surfaceReplay))
        look = {2, -.16};
    cameraView_ = camera_.update(snapshot, scene, alpha, elapsed, {look, pitch_, mode});
    // Blend between the swimmer's eye and the flight eye above the
    // free surface. Sweep the extra rise independently of arm retraction.
    flightBlend_ = arriving_ ? 1. : std::lerp(flightBlend_, ascent_ ? 1. : 0., -std::expm1(-12. * elapsed));
    arriving_ = false;
    if (flightBlend_ > 1.e-5) {
        const D up = unitDirection(cameraView_.eye);
        const double radius = glm::length(flightDatum(definition_, snapshot.current.foot)) + 1.75;
        const double rise = (radius - glm::length(cameraView_.eye)) * flightBlend_;
        if (rise > 0.) {
            const auto probe = p::rigid::cast(scene, p::rigid::WorldSphereSweep{
                cameraView_.eye, up, rise, c::CameraConfig{}.radius});
            if (std::holds_alternative<p::rigid::Miss>(probe))
                cameraView_.eye += up * rise;
            else
                cameraView_.visibility = std::holds_alternative<p::rigid::Pending>(probe)
                    ? c::Visibility::pending : c::Visibility::obstructed;
        }
    }
    const auto water = waterAt(definition_, scene, cameraView_.eye,
                               glm::vec3(unitDirection(cameraView_.eye)), .09f);
    if (const auto *column = std::get_if<p::Submerged>(&water))
        eyeDepth_ = column->depth;
    else if (std::holds_alternative<p::Dry>(water))
        eyeDepth_ = 0;
    // Pending retains the last verified optical medium.
    sample_ = snapshot.sample(alpha);
    const auto bodies = sim_.world().snapshot();
    count_ = bodies.bodies.size();
    bodies.interpolate(alpha, std::span(cargo_).first(count_));
    for (std::size_t i = 0; i < count_; ++i)
        indices_[i] = unsigned(bodies.bodies[i].id - 1);
    // Use the same interpolated OBBs as the draw. The nearest point at
    // shin height limits the stride while the controller pushes the load.
    std::optional<float> clearance;
    for (std::size_t i = 0; i < count_; ++i) {
        const auto half = crateHalf[indices_[i]];
        const auto q = cargo_[i].rotation;
        const auto origin = glm::conjugate(q) * (glm::vec3(sample_.foot - cargo_[i].center) + .3f * sample_.up);
        const auto delta = q * (glm::clamp(origin, -half, half) - origin);
        const float gap = glm::dot(delta, sample_.forward);
        if (gap > 0 && glm::length(delta - sample_.forward * gap) < .24f && (!clearance || gap < *clearance))
            clearance = gap;
    }
    const auto start = std::chrono::steady_clock::now();
    animation_ = driver_.update(snapshot, scene, alpha, elapsed, clearance);
    work_.animationMicros += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
}

// A still capture needs the terminal pose on the first ready frame.
// Multi-frame runs spread the same inputs over actual GPU submissions.
void PlanetSurface::replayInputs(std::string_view name) {
    const bool hill = name == "hill", arm = name == "arm";
    const bool pace = paceReplay(name);
    // Still captures show ascent. A sequence follows the same input through touchdown.
    const bool fullJump = name == "jump" && !config_.sequence.empty();
    const unsigned ticks = fullJump ? 178 : name == "wade" ? 77 : name == "swim" ? 302 : name == "dive" ? 470 :
                           name == "push" ? 164 : name == "jump" ? 111 : name == "mantle" ? 139 :
                           hill ? 58 : arm ? 32 : 90;
    pitch_ = arm ? -.092 : hill ? -.27 : name == "swim" ? -.25 : -.18;
    if (!replay_) {
        // Recorded routes retain their original input speeds. Walk uses
        // exactly the interactive spawn pace, with no wheel or sprint input.
        if (name != "walk") {
            input_.paceSpeed = p::LocomotionConfig{}.jog;
            if (pace) adjustPace(name == "walk_slow" ? -10.f : -1.f);
        }
        input_.sprint = name == "sprint";
        const auto bodies = sim_.world().snapshot().bodies;
        replay_.emplace(sim_.current().foot, bodies.empty() ? std::optional<D>{} : bodies.front().current.center);
    }
    const unsigned frames = config_.capture.empty() ? std::min(config_.frames, ticks) : 1u;
    if (replay_->frame == frames) return;
    const unsigned end = (++replay_->frame * ticks) / frames;
    for (unsigned n = unsigned(sim_.committed().tick); n < end; ++n) {
        if (hill && n == 0)
            input_.yaw = {1, 1.45};
        if ((name == "jump" || name == "crouch" || pace) && n == 0)
            input_.yaw = {1, -1.5};
        input_.forward = float(hill || pace || coast(name) || (name == "push" && n >= 90) ||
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
            if (coast(name)) input_.yaw = {2, -1.26};
            if (name == "jump" || name == "crouch" || pace) input_.yaw = {2, -.47};
        }
        present(1., 1./60.);
    }
    if (end != ticks) return;
    const auto &box = replay_->box;
    if (pace && std::abs(speed() - (input_.sprint ? p::LocomotionConfig{}.sprint : paceSpeed())) > .05)
        throw std::runtime_error(std::format("{} missed target pace at {:.3f} m/s", name, speed()));
    const auto expected = fullJump ? "GROUNDED" : name == "wade" ? "WADING" : name == "swim" ? "SWIMMING" :
                          name == "dive" ? "UNDERWATER" : name == "jump" ? "AIRBORNE" :
                          name == "crouch" ? "CROUCH" : name == "mantle" ? "MANTLE" :
                          name == "sprint" ? "SPRINT" : "GROUNDED";
    if (label() != expected || (arm && cameraView_.visibility != c::Visibility::obstructed) ||
        (name == "dive" && eyeDepth_ <= 0) || (name == "push" && !sim_.pushes()))
        throw std::runtime_error(std::format("surface replay {} missed its target, state {}", name, label()));
    std::clog << std::format("[PlanetCharacter] {} ticks={} state={} distance={:.3f} arm={:.4f} depth={:.3f} pushes={} box_m={:.4f} ik={:.2f},{:.2f}\n",
        name, ticks, label(), glm::distance(replay_->start, sim_.current().foot), cameraView_.arm, eyeDepth_, sim_.pushes(),
        box ? glm::distance(*box, cargo_[0].center) : 0., animation_.feet[0].weight, animation_.feet[1].weight);
}

std::optional<double> PlanetSurface::takeoff() const {
    // Hand the eye to flight only after the spring arm has retracted.
    if (flightBlend_ < .994 || cameraView_.arm >= .025 || cameraView_.visibility != c::Visibility::clear)
        return std::nullopt;
    return ascent_;
}

void PlanetSurface::update(const TileStream &stream, const InputState &keys, const FrameTiming &time, RoadCover roads) {
    sim_.sync(stream, roads);
    if (terrainEpoch_ != stream.stats().epoch) {
        terrainEpoch_ = stream.stats().epoch;
        std::erase_if(beds_, [&](const auto &entry) {
            return std::ranges::none_of(stream.active(), [&](const Lease &tile) {
                return tile->patch == entry.first && tile->checksum == entry.second.first;
            });
        });
    }
    if (!config_.surfaceReplay.empty()) {
        replayInputs(config_.surfaceReplay);
        return;
    }
    if (config_.site=="highway_surface_walk" || config_.site=="city_portal_walk") {
        input_.forward=1.f;
        input_.paceSpeed=2.1f;
        tick();
        present(1.,1./60.);
        return;
    }
    if (keys.button(Key::r).pressed) {
        try {
            driver_.replace(model_.reloadMotions());
        } catch (const std::runtime_error &error) {
            std::cerr << "[PlanetCharacter] Animation reload rejected: " << error.what() << '\n';
        }
    }
    if (keys.button(Key::o).pressed)
        ascent_ = 65.;
    // A wheel impulse on the touchdown frame already went to orbital navigation.
    else if (const float wheel = keys.mouseWheel().y; wheel != 0 && !ascent_ && !arriving_)
        adjustPace(wheel);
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

// Under water replace the opaque water skin with the exact stitched
// collision bed. Only active nearby tiles need a second GPU mesh.
std::shared_ptr<const Mesh> PlanetSurface::terrainMesh(const Lease &tile) {
    if (eyeDepth_ == 0 || tile->patch.tile.level < 15)
        return {tile, &tile->mesh};
    const auto found = beds_.find(tile->patch);
    if (found != beds_.end())
        return found->second.second;
    ++work_.bedBuilds;
    auto bed = std::make_shared<Mesh>(tile->mesh);
    for (std::size_t i = 0; i < bed->vertices.size(); ++i) {
        auto &v = bed->vertices[i];
        const auto position = tile->collision[i];
        v.position = relativeFloat(position, tile->origin);
        if (v.metalRough.x >= .5f) {
            v.metalRough.x = 0;
            v.albedo = {.32f, .395f, .29f};
        }
    }
    std::vector<glm::vec3> normals(bed->vertices.size(),glm::vec3(0));
    for (std::size_t i = 0; i < bed->indices.size(); i += 3) {
        auto &a = bed->vertices[bed->indices[i]], &b = bed->vertices[bed->indices[i+1]];
        auto &c = bed->vertices[bed->indices[i+2]];
        const auto n = glm::cross(b.position-a.position, c.position-a.position);
        for (std::size_t j = 0; j < 3; ++j)
            normals[bed->indices[i+j]] += n;
    }
    // Stitched edges deliberately leave odd midpoints unreferenced.
    for (auto index : bed->indices) {
        const auto length = glm::length(normals[index]);
        if (!(length > 0)) throw std::logic_error("degenerate active bed");
        bed->vertices[index].normal = normals[index] / length;
    }
    bed->finalize();
    beds_.emplace(tile->patch, std::pair{tile->checksum, bed});
    return bed;
}

void PlanetSurface::reserveCargo(std::vector<glm::dvec4> &areas) const {
    // Use the rendered pose, including interpolation during a push. The bounding
    // sphere covers tipped cases and leaves space for a player on either side.
    constexpr double clearance = .65;
    for (std::size_t i = 0; i < count_; ++i)
        areas.emplace_back(glm::normalize(cargo_[i].center), glm::length(D(crateHalf[indices_[i]])) + clearance);
}

void PlanetSurface::draw(Frame &frame, unsigned width, unsigned height) {
    for (std::size_t i = 0; i < count_; ++i)
        drawCargo(frame, indices_[i], cargo_[i], cameraView_.eye);
    // Retain the same vertex allocations through first-person and arm occlusion.
    for (const auto &part : body_)
        frame.residentMeshes.push_back(part.mesh);
    work_.jointMicros = 0;
    if (cameraView_.arm > .65) {
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        const auto palette = model_.joints(profile_, animation_.pose);
        work_.jointMicros = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        const auto offset = static_cast<std::uint32_t>(frame.joints.size());
        frame.joints.insert(frame.joints.end(), palette.begin(), palette.end());
        const glm::mat4 model{{glm::cross(sample_.forward, sample_.up), 0}, {sample_.forward, 0},
                              {sample_.up, 0}, {relativeFloat(sample_.foot, cameraView_.eye), 1}};
        // The local player is the camera subject. Bind-pose subset bounds
        // cannot cull animated limbs, hair tips or their cast shadows.
        for (const auto &part : body_) {
            ++frame.visible;
            for (const auto &subset : part.mesh->subsets) {
                Draw draw{part.mesh, subset.first, subset.count, true, frame.shadows, model, part.material};
                draw.jointCount = part.mesh->jointCount;
                if (draw.jointCount)
                    draw.jointOffset = offset;
                frame.draws.push_back(draw);
                if (part.strands) {
                    draw.strandFringe = true;
                    draw.castsShadow = false;
                    frame.draws.push_back(std::move(draw));
                }
            }
        }
    }
    if (config_.hideHud) return;
    const auto state = label();
    const float target = state == "SPRINT" ? p::LocomotionConfig{}.sprint : paceSpeed();
    const auto paceCm = unsigned(std::lround(100.f * target));
    if (label_ != state || third_ != hudThird_ || paceCm != hudPaceCm_ || width != hudWidth_ || height != hudHeight_) {
        ++work_.hudBuilds;
        hud_ = surfaceHud(state, third_, paceCm, width, height);
        label_ = state;
        hudPaceCm_ = paceCm;
        hudThird_ = third_;
        hudWidth_ = width;
        hudHeight_ = height;
    }
    frame.overlay = hud_;
}
} // namespace omg::planet
