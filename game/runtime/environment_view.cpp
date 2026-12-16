#include "game/runtime/environment_view.hpp"
#include "game/runtime/surface_maps.hpp"
#include <algorithm>
#include <glm/packing.hpp>
#include <iostream>
namespace omg::env {
EnvironmentView::EnvironmentView(TaskSystem &jobs, planet::Definition d, const RuntimeConfig &c, std::optional<double> restoredHour)
    : jobs_(jobs), current_(d) {
    if (restoredHour)
        current_.tick(*restoredHour, 1.);
    else if (!c.environmentLog.empty() && std::filesystem::exists(c.environmentLog))
        current_ = World::restore(c.environmentLog, d);
    else
        current_.advance(c.weatherHours);
}
Outdoor EnvironmentView::outdoorAt(glm::dvec3 up, double height) const {
    const auto local = current_.local(up, height);
    return {local.temperature, local.pressure, local.humidity, local.irradiance};
}
void EnvironmentView::publish() {
    update_->get();
    update_.reset();
    inFlight_ = 0;
    current_ = std::move(*next_);
    next_.reset();
    corners_.clear();
}
void EnvironmentView::tick(double hours) {
    pending_ += hours;
    if (update_ && update_->state() == TaskState::completed)
        publish();
    if (update_ && update_->state() == TaskState::failed)
        update_->get();
    if (update_ || !current_.stepDue(pending_))
        return;
    double batch = std::min(24., pending_);
    next_ = std::make_shared<World>(current_);
    update_ = jobs_.submit([w = next_, batch] { w->tick(batch, 1.); });
    pending_ -= batch;
    inFlight_ = batch;
}
D EnvironmentView::light(Frame &f, D up) {
    auto &c = current_.grid()[current_.index(up)];
    auto sky = current_.local(up, c.height);
    auto sun = sunlight(current_.orbit(), current_.time() + pending_ + inFlight_, c);
    float day = glm::smoothstep(-.15f, .42f, float(glm::dot(up, sun.direction)));
    float air = std::exp(-f.altitude / 24000.f);
    glm::vec3 haze = glm::mix(glm::vec3(.16, .42, .83), glm::vec3(.46, .53, .63), float(sky.cloud));
    f.clear = glm::mix(glm::vec3(.001f, .002f, .005f), haze, day * air);
    f.sky = {glm::vec3(up), float(sky.cloud)};
    f.fog = {f.clear, std::max(1.e-14f, air * float(.000005 + .000045 * sky.humidity * sky.humidity +
                                                    .00008 * sky.cloud))};
    f.light.intensity = 5.4f * (1.f - air * float(.65 * sky.cloud)) *
                        glm::mix(glm::smoothstep(0.f, .12f, float(glm::dot(up, sun.direction))), 1.f,
                                 glm::smoothstep(5000.f, 150000.f, f.altitude));
    return sun.direction;
}
glm::uvec4 EnvironmentView::climate(const planet::Terrain &t) {
    auto [it, inserted] = corners_.try_emplace(t.patch.tile);
    if (inserted) {
        for (unsigned j = 0; j < 4; ++j) {
            auto p = t.collision[((j >> 1) * (planet::cells + 1) + (j & 1)) * planet::cells];
            auto x = current_.local(p, glm::length(p) - current_.radius());
            it->second[j] = glm::packUnorm4x8(glm::vec4(x.wet, x.snow, x.vegetation, x.autumn));
        }
    }
    return it->second;
}
void EnvironmentView::terrain(Frame &f, size_t first, const planet::Terrain &t) {
    if (first == f.draws.size())
        return;
    const auto field=climate(t);
    for (auto i = first; i < f.draws.size(); ++i) {
        auto &d = f.draws[i];
        d.climate = field;
        if (t.patch.tile.level>=15)
            d.material = meadow();
        d.material.ao =
            .06f + .94f * glm::smoothstep(-.15f, .22f,
                                          float(glm::dot(glm::normalize(t.origin), D(f.light.direction))));
    }
}
NatureCounts EnvironmentView::plants(Frame &f, const planet::Definition &d, std::span<const planet::Lease> cover,
                             D eye, glm::mat4 planetToScene, std::span<const glm::dvec4> reserves) {
    if (corners_.size() > 2048)
        corners_.clear();
    auto first = f.draws.size();
    const auto counts = foliage_.draw(f, current_, d, cover, eye, jobs_, planetToScene, reserves);
    const auto up = glm::mat3(planetToScene) * glm::vec3(glm::normalize(eye));
    float day = glm::smoothstep(-.15f, .22f, glm::dot(up, f.light.direction));
    for (auto i = first; i < f.draws.size(); ++i)
        f.draws[i].material.ao = .06f + .94f * day;
    return counts;
}
void EnvironmentView::finish(const RuntimeConfig &c) {
    if (update_)
        publish();
    current_.tick(pending_, 1.);
    pending_ = 0.;
    if (!c.environmentLog.empty())
        current_.save(c.environmentLog);
    std::clog << "[Environment] hour=" << current_.time() << " cells=" << current_.grid().size()
              << " residual_kg=" << current_.residual() << '\n';
}
} // namespace omg::env
