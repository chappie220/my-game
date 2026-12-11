#pragma once
#include "game/runtime/foliage.hpp"
#include "game/runtime/runtime.hpp"
#include <optional>
#include <map>
namespace omg::env {
class EnvironmentView {
    TaskSystem &jobs_;
    World current_;
    Foliage foliage_;
    std::shared_ptr<World> next_;
    std::optional<Task> update_;
    double pending_{}, inFlight_{};
    std::map<planet::Tile, glm::uvec4> corners_;
    void publish();

  public:
    EnvironmentView(TaskSystem &, planet::Definition, const RuntimeConfig &);
    void tick(double hours);
    D light(Frame &, D up);
    void terrain(Frame &, size_t first, const planet::Terrain &);
    void plants(Frame &, const planet::Definition &, std::span<const planet::Lease>, D);
    void finish(const RuntimeConfig &);
};
} // namespace omg::env
