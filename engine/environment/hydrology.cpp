#include "engine/environment/fields.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <stdexcept>

namespace omg::env {
namespace {
struct Profile {
    double grain, porosity, permeability, capacity;
};
void profile(Cell &c) {
    // Grain in mm, porosity as fraction, infiltration in mm/h and storage in mm.
    constexpr Profile profiles[] = {{.65, .35, 22, 72}, {.002, .48, 1, 175}, {.08, .44, 7, 135},
                                    {8, .21, 3, 45},    {.04, .25, .04, 65}, {.16, .70, 11, 220}};
    c.soil = c.soilK < 271.15                      ? Soil::frozen
             : c.rock > .58                        ? Soil::rocky
             : c.sand > .42                        ? Soil::sand
             : c.organic > .085                    ? Soil::organic
             : c.deposited > 1 || c.moisture > 150 ? Soil::clay
                                                   : Soil::loam;
    const auto p = profiles[static_cast<unsigned>(c.soil)];
    c.grain = p.grain;
    c.porosity = p.porosity;
    c.permeability = p.permeability / (1. + 2. * c.slope);
    c.capacity = p.capacity;
    c.nutrients = std::clamp(.25 + 5 * c.organic + .01 * c.deposited - .2 * c.sand - .1 * c.rock, 0., 1.);
}

void validate(std::span<const Cell> cells, bool routed) {
    if (cells.empty() || cells.size() > static_cast<size_t>(std::numeric_limits<int>::max()))
        throw std::invalid_argument("invalid drainage extent");
    for (const auto &c : cells) {
        if (!(c.area > 0 && c.area <= 1e18 && std::abs(c.height) <= 1e6 && c.slope >= 0 && c.slope < 1e8 &&
              c.rock >= 0 && c.rock <= 1 && c.sand >= 0 && c.sand <= 1 && !(c.ocean && c.closed)))
            throw std::invalid_argument("invalid drainage geometry");
        if (!routed) {
            for (auto j : c.adjacent)
                if (j >= cells.size())
                    throw std::invalid_argument("missing drainage neighbor");
        } else if ((c.receiver < 0) != (c.ocean || c.closed) || c.receiver < -1 ||
                   c.receiver >= static_cast<int>(cells.size()) ||
                   (c.receiver >= 0 &&
                    std::ranges::find(c.adjacent, static_cast<unsigned>(c.receiver)) == c.adjacent.end()) ||
                   !(c.catchment > 0 && std::isfinite(c.spill) && c.capacity > 0 && c.permeability >= 0))
            throw std::invalid_argument("invalid drainage receiver");
        for (double value :
             {c.precip, c.water, c.snow, c.moisture, c.groundwater, c.sediment, c.weathered, c.erosion,
              c.deposited, c.organic, c.air, c.soilK, c.surface, c.vegetation, c.irradiance})
            if (!(value >= 0 && value < 1e15))
                throw std::invalid_argument("invalid land state");
    }
}

// A daily regolith budget. Weathering weakens bedrock without exporting mass.
void geology(Cell &c) {
    const double wet = std::min(1., c.moisture / c.capacity + c.water * .01);
    const double thaw = (c.air < 273.15) != (c.soilK < 273.15) ? 1. : 0.;
    const double physical = (.00008 + .00045 * thaw * wet) * (1 + std::min(2., c.slope));
    const double chemical = .00015 * wet * std::clamp((c.soilK - 265.) / 32., 0., 2.);
    c.weathered += (physical + chemical) * (1. - .65 * c.rock);
    const double unstable = std::max(0., c.slope - .55 - .3 * c.vegetation + .15 * wet);
    const double scour = .0004 * c.runoff * (.02 + std::min(1., c.slope)) * (1. - .75 * c.vegetation);
    const double cut =
        std::min({.02, std::max(0., c.weathered + c.deposited - c.erosion), scour + .001 * unstable * wet});
    c.erosion += cut;
    c.sediment += cut;
    const double settle = c.sediment / (1. + c.runoff * (1. + c.slope * 10.));
    c.sediment -= settle;
    c.deposited += settle;
    c.height += (settle - cut) / 2200.;
    c.organic = std::clamp(c.organic + .00045 * c.vegetation * wet - .002 * c.organic, 0., .25);
}
} // namespace

void drainage(std::span<Cell> cells) {
    validate(cells, false);
    using Node = std::pair<double, unsigned>;
    std::priority_queue<Node, std::vector<Node>, std::greater<>> frontier;
    std::vector<unsigned> order;
    order.reserve(cells.size());
    if (std::ranges::none_of(cells, [](const Cell &c) { return c.closed || c.ocean; }))
        std::ranges::min_element(cells, {}, &Cell::height)->closed = true;
    for (unsigned i = 0; i < cells.size(); ++i) {
        auto &c = cells[i];
        c.receiver = -1;
        c.catchment = c.area;
        c.spill = std::numeric_limits<double>::infinity();
        if (c.ocean || c.closed) {
            c.basin = i;
            c.spill = c.height;
            frontier.emplace(c.spill, i);
        }
        if (!c.ocean)
            profile(c);
    }
    // A parent is always popped earlier, even along a flat spillway.
    while (!frontier.empty()) {
        const auto [level, i] = frontier.top();
        frontier.pop();
        order.push_back(i);
        for (auto j : cells[i].adjacent) {
            auto &n = cells[j];
            if (std::isfinite(n.spill))
                continue;
            n.spill = std::max(n.height, level);
            n.basin = cells[i].basin;
            n.receiver = static_cast<int>(i);
            frontier.emplace(n.spill, j);
        }
    }
    if (order.size() != cells.size())
        throw std::invalid_argument("disconnected drainage grid");
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        const auto &c = cells[*it];
        if (c.receiver >= 0)
            cells[c.receiver].catchment += c.catchment;
    }
}

void hydrology(std::span<Cell> cells, uint64_t hour, Budget &budget) {
    validate(cells, true);
    struct Flux {
        double water{}, sediment{};
    };
    std::vector<Flux> incoming(cells.size());
    for (auto &c : cells) {
        c.infiltration = c.runoff = c.flow = 0;
        if (c.ocean) {
            budget.oceanRain += c.precip * c.area;
            continue;
        }
        const double frozen = c.precip * std::clamp((274.15 - c.air) * .5, 0., 1.);
        c.snow += frozen;
        const double melt =
            std::min(c.snow, std::max(0., c.air - 273.15) * .15 + std::max(0., c.surface - 273.15) * .08);
        c.snow -= melt;
        c.water += c.precip - frozen + melt;
        c.infiltration = std::min({c.water, c.permeability, std::max(0., c.capacity - c.moisture)});
        c.water -= c.infiltration;
        c.moisture += c.infiltration;
        const double recharge =
            std::max(0., c.moisture - .65 * c.capacity) * std::min(.25, c.permeability * .015);
        c.moisture -= recharge;
        c.groundwater += recharge;
        const double base = c.groundwater * .0008;
        c.groundwater -= base;
        c.water += base;
        if (c.receiver < 0)
            continue;
        const auto &down = cells[c.receiver];
        const double excess = std::max(0., c.water - 1000. * (c.spill - c.height));
        const double reach = std::sqrt(c.area);
        const double gradient = std::max(0., c.spill - down.spill) / reach;
        const double velocity = std::min(5., .35 + 35. * std::sqrt(gradient));
        const double throughput = 3600. * (1. + std::sqrt(c.catchment) * .035) * 1000. / c.area;
        c.runoff = std::min(excess * std::min(1., 3600. * velocity / reach), throughput);
        c.flow = c.runoff * c.area / 3600000.;
        const double solids = c.water > 0 ? c.sediment * (c.runoff / c.water) : 0.;
        c.water -= c.runoff;
        c.sediment -= solids;
        auto &flux = incoming[c.receiver];
        flux.water += c.runoff * c.area;
        flux.sediment += solids * c.area;
    }
    for (unsigned i = 0; i < cells.size(); ++i) {
        auto &c = cells[i];
        const auto f = incoming[i];
        if (c.ocean) {
            budget.discharge += f.water;
            budget.sedimentExport += f.sediment;
        } else {
            c.water += f.water / c.area;
            c.sediment += f.sediment / c.area;
            if (hour % 24 == 0)
                geology(c);
        }
    }
    if (hour % 24 == 0)
        drainage(cells);
}
} // namespace omg::env
