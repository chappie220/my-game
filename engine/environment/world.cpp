#include "engine/environment/world.hpp"
#include "engine/planet/coordinates.hpp"
#include <algorithm>
#include <chrono>
#include <numbers>
namespace omg::env {
namespace {
double triangle(D a, D b, D c) {
    return 2 * std::atan2(std::abs(glm::dot(a, glm::cross(b, c))),
                          1. + glm::dot(a, b) + glm::dot(a, c) + glm::dot(b, c));
}
unsigned id(planet::Tile t) { return ((t.face << t.level) + t.y) * (1u << t.level) + t.x; }
} // namespace
World::World(planet::Definition def, unsigned level, unsigned buildings, Orbit orbit)
    : def_(def), level_(level), orbit_(orbit) {
    def.validate();
    if (level < 1 || level > 6 || buildings > 4096 ||
        !(orbit.rotationHours >= 8 && orbit.rotationHours <= 80 && orbit.yearDays >= 30 &&
          orbit.yearDays <= 2000 && std::abs(orbit.tilt) <= 1.57 && orbit.flux >= 800 &&
          orbit.flux <= 1700))
        throw std::invalid_argument("environment configuration outside model domain");
    unsigned n = 1u << level;
    grid_.resize(6 * n * n);
    communities_.resize(grid_.size());
    std::vector<unsigned> land;
    for (unsigned i = 0; i < grid_.size(); ++i) {
        auto &c = grid_[i];
        auto t = c.tile = {i / (n * n), level, i % n, (i / n) % n};
        c.up = direction(t);
        D a = direction(t, 0, 0), b = direction(t, 16, 0), d = direction(t, 16, 16),
          e = direction(t, 0, 16);
        c.area = (triangle(a, b, d) + triangle(a, d, e)) * def.radius * def.radius;
        unsigned j = 0;
        for (auto edge : {planet::Left, planet::Right, planet::Bottom, planet::Top})
            c.adjacent[j++] = id(neighbor(t, edge));
        auto s = sample(def, c.up);
        c.normal = s.normal;
        c.height = s.height;
        c.rock = s.rock;
        c.sand = s.sand;
        c.slope = std::tan(std::acos(std::clamp(glm::dot(c.normal, c.up), .01, 1.)));
        c.ocean = s.water >= .5;
        if (c.ocean)
            c.moisture = c.groundwater = c.vegetation = 0;
        else
            land.push_back(i);
        c.air = c.surface = c.soilK = 301 - 44 * c.up.y * c.up.y - .006 * c.height;
        c.vapor = std::clamp(22 * std::exp(.063 * (c.air - 297)) * (c.ocean ? 1. : .6), .05, 40.);
        if(def.macro.tier && !c.ocean)
            c.vapor=std::clamp(c.vapor*(1.+1.35*s.moistureResidual),.05,40.);
        c.pressure = 101325 * std::exp(-c.height / 8400);
        const double saturation = 611.2 * std::exp(17.67 * (c.air - 273.15) / (c.air - 29.65));
        const double column = .30 * c.pressure / 9.81;
        c.vapor = std::min(c.vapor, column * .622 * saturation / (c.pressure - .378 * saturation));
        c.specific = c.vapor / column;
        c.vaporPressure = c.pressure * c.specific / (.622 + .378 * c.specific);
        c.rh = std::min(1., c.vaporPressure / saturation);
        c.density = c.pressure / (287. * c.air * (1 + .608 * c.specific));
        auto sun = sunlight(orbit, 0, c);
        c.irradiance = sun.irradiance;
        c.daylight = sun.daylightHours;
    }
    for (auto i : land) {
        auto &c = grid_[i];
        if (std::ranges::all_of(c.adjacent, [&](auto j) { return grid_[j].height > c.height; })) {
            c.closed = true;
            break;
        }
    }
    drainage(grid_);
    for (unsigned i = 0; i < buildings; ++i) {
        auto &house = buildings_.emplace_back(Building{land.empty() ? 0 : land[i % land.size()]});
        for (auto &r : house.rooms) {
            r.capacity = 3e6;
            r.conductance = 65;
            r.glazing = 1;
            r.leakage = .005;
        }
        house.rooms[0].occupants = 2;
        house.rooms[1].ventilation = .012;
    }
    initial_ = inventory();
}
unsigned World::index(D p) const { return id(planet::locate(p, level_)); }
long double World::inventory() const {
    long double m = 0;
    for (auto &c : grid_)
        m += static_cast<long double>(c.area) * (c.vapor + c.snow + c.moisture + c.water + c.groundwater);
    return m;
}
long double World::residual() const {
    return inventory() - initial_ - budget_.oceanEvap + budget_.oceanRain + budget_.discharge;
}
size_t World::bytes() const {
    return sizeof(*this) + grid_.capacity() * sizeof(Cell) + communities_.capacity() * sizeof(Community) +
           buildings_.capacity() * sizeof(Building) + events_.capacity() * sizeof(Event);
}
void World::advance(unsigned hours, Costs *costs) {
    if (hours > 1000000)
        throw std::invalid_argument("excessive catch-up");
    using Clock = std::chrono::steady_clock;
    for (unsigned k = 0; k < hours; ++k) {
        auto start = Clock::now();
        auto lap = [&](double &ms) {
            auto now = Clock::now();
            ms += std::chrono::duration<double, std::milli>(now - start).count();
            start = now;
        };
        weather(grid_, orbit_, hour_ + 1, budget_);
        if (costs)
            lap(costs->weatherMs);
        hydrology(grid_, hour_ + 1, budget_);
        if (costs)
            lap(costs->waterMs);
        ++hour_;
        for (unsigned i = 0; i < grid_.size(); ++i)
            ecology(grid_[i], communities_[i], hour_);
        if (costs)
            lap(costs->ecologyMs);
        for (auto &b : buildings_) {
            const auto &c = grid_[b.region];
            indoorStep(b.rooms, {&b.door, 1}, {c.air, c.pressure, std::clamp(c.rh, 0., 1.), c.irradiance},
                       3600);
        }
        if (costs)
            lap(costs->indoorMs);
    }
}
namespace {
// Absorb roundoff from splitting a whole hour across many render frames.
double snapHour(double hours) {
    const double nearest = std::round(hours);
    return nearest > 0 && std::abs(hours - nearest) <= 1.e-12 ? nearest : hours;
}
} // namespace
bool World::stepDue(double hours) const { return snapHour(fraction_ + hours) >= 1.; }
void World::tick(double seconds, double speed, bool paused) {
    if (!(std::isfinite(seconds) && std::isfinite(speed) && seconds >= 0 && speed >= 0 &&
          seconds * speed <= 1000000))
        throw std::invalid_argument("invalid environmental time");
    if (paused)
        return;
    const double t = snapHour(fraction_ + seconds * speed);
    auto steps = static_cast<unsigned>(t);
    advance(steps);
    fraction_ = t - steps;
}
void World::occupy(unsigned building, unsigned people, bool window) {
    if (building >= buildings_.size() || people > 16)
        throw std::invalid_argument("invalid occupancy");
    events_.push_back({hour_, building, people, window});
    auto &r = buildings_[building].rooms[0];
    r.occupants = people;
    r.window = window ? .12 : 0.;
}
Local World::local(D p, double elevation) const {
    p = planet::unitDirection(p);
    if (!(std::abs(elevation) <= 20000))
        throw std::invalid_argument("altitude outside model domain");
    // Compact kernel on the sphere, independent of which face owns an edge.
    Local out;
    double total = 0;
    double scale = double(1u << level_) / 2.6;
    for (size_t i = 0; i < grid_.size(); ++i) {
        const auto &c = grid_[i];
        D delta = p - c.up;
        double r = glm::dot(delta, delta) * scale * scale;
        if (r >= 1)
            continue;
        double w = (1 - r) * (1 - r) * (1 - r);
        total += w;
        out.temperature += w * (c.air + .006 * (c.height - elevation));
        out.humidity += w * c.rh;
        out.pressure += w * c.pressure * std::exp((c.height - elevation) / 8400.);
        out.wet +=
            w *
            std::clamp(.6 * c.moisture / std::max(1., c.capacity) + c.water * .15 + c.precip * .2, 0., 1.);
        out.snow += w * std::min(1., c.snow / 30.);
        out.cloud += w * c.cloud;
        out.irradiance += w * c.irradiance;
        out.wind += w * c.wind;
        out.vegetation += w * c.vegetation;
        const auto &b = communities_[i];
        auto stage = b.plants[b.best].stage;
        out.autumn += w * (stage == Stage::autumn || stage == Stage::wilting || stage == Stage::dormant);
    }
    out.temperature /= total;
    out.wet /= total;
    out.humidity /= total;
    out.cloud /= total;
    out.snow /= total;
    out.autumn /= total;
    out.pressure /= total;
    out.vegetation /= total;
    out.irradiance /= total;
    out.wind = (out.wind - p * glm::dot(p, out.wind)) / total * std::exp(-.55 * out.vegetation);
    return out;
}
} // namespace omg::env
