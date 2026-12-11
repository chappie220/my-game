#pragma once
#include "engine/environment/ecology.hpp"
#include "engine/environment/indoor.hpp"
#include "engine/threading/task_system.hpp"
#include <filesystem>
namespace omg::env {
struct Costs {
    double weatherMs{}, waterMs{}, ecologyMs{}, indoorMs{};
};
struct Local {
    double temperature{}, wet{}, snow{}, cloud{}, humidity{}, vegetation{}, autumn{}, pressure{},
        irradiance{};
    D wind{};
};
struct Building {
    unsigned region;
    std::array<Room, 2> rooms{room(60), room(90)};
    Door door{0, 1, .03};
};
struct Event {
    uint64_t hour;
    unsigned building, occupants;
    bool window;
    bool operator==(const Event &) const = default;
};
class World {
    planet::Definition def_;
    unsigned level_;
    Orbit orbit_;
    std::vector<Cell> grid_;
    std::vector<Community> communities_;
    std::vector<Building> buildings_;
    std::vector<Event> events_;
    Budget budget_{};
    uint64_t hour_{};
    double fraction_{};
    long double initial_{};
    long double inventory() const;

  public:
    explicit World(planet::Definition def = {}, unsigned level = 3, unsigned buildings = 1,
                   Orbit orbit = {});
    void advance(unsigned hours, Costs *costs = nullptr);
    bool stepDue(double hours) const;
    void tick(double seconds, double hoursPerSecond, bool paused = false);
    void occupy(unsigned building, unsigned people, bool window);
    unsigned index(D up) const;
    Local local(D up, double elevation) const;
    void report(const std::filesystem::path &) const;
    void save(const std::filesystem::path &) const;
    static World restore(const std::filesystem::path &, planet::Definition);
    double radius() const { return def_.radius; }
    auto hour() const { return hour_; }
    auto time() const { return hour_ + fraction_; }
    const auto &orbit() const { return orbit_; }
    const auto &grid() const { return grid_; }
    const auto &communities() const { return communities_; }
    const auto &buildings() const { return buildings_; }
    const auto &budget() const { return budget_; }
    long double residual() const;
    size_t bytes() const;
};
} // namespace omg::env
