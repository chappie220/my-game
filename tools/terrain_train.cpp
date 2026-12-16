#include "engine/terrain/diffusion_terrain.hpp"
#include "tools/flow_train.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <random>

namespace {
using omg::planet::Landform;
using omg::train::Example;

// Non-dimensional hillslope, unit grid spacing. Closed sides with a one-cell
// catchment halo around the 8x8 interior used to supervise the transformer.
constexpr int width = 10, count = width * width;
using Grid = std::array<float, count>;
struct Hillslope {
    Grid bed{}, soil{}, water{}, load{}, scour{};

    void storm(float rain, float phase) {
        Grid dw{}, dl{}, creep{}, erosion{};
        for (float &w : water)
            w += rain;
        for (int i = 0; i < count; ++i) {
            const auto height = [&](int j) { return bed[j] + soil[j]; };
            int outlet = i;
            float head = height(i) + water[i], drop = 0;
            for (int j : {i - width, i + width, i - 1, i + 1}) {
                if (j < 0 || j >= count || std::abs(j % width - i % width) > 1)
                    continue;
                float slope = height(i) - height(j);
                float flux = std::min(.125f * soil[i], .12f * std::max(0.f, slope - .57f));
                creep[i] -= flux;
                creep[j] += flux;
                float dh = head - height(j) - water[j];
                if (dh > drop) {
                    drop = dh;
                    outlet = j;
                }
            }
            float discharge = std::min(.75f * water[i], .45f * drop);
            dw[i] -= discharge;
            dw[outlet] += discharge;
            float transport = discharge / water[i] * load[i];
            dl[i] -= transport;
            dl[outlet] += transport;

            // Exchange suspended sediment with the bed. Soft beds weather
            // faster; exposed resistant layers retain the terrace steps.
            float capacity = discharge * std::sqrt(drop);
            float excess = .4f * (capacity - (load[i] - transport));
            float loose = std::min(.5f * soil[i], excess);
            float hardness = .58f + .4f * std::sin(phase + 9.f * bed[i]);
            float cut = (excess - loose) * (1.f - hardness);
            creep[i] -= loose;
            erosion[i] = cut;
            dl[i] += loose + cut;
        }
        for (int i = 0; i < count; ++i) {
            water[i] = .81f * (water[i] + dw[i]);
            load[i] += dl[i];
            soil[i] += creep[i];
            bed[i] -= erosion[i];
            scour[i] += erosion[i];
        }
    }
};

Example make(std::mt19937 &rng) {
    auto unit = [&]() { return float(rng() >> 8) * 0x1p-24f; };
    auto kind = static_cast<Landform>(rng() % 5);
    float angle = unit() * 2 * std::numbers::pi_v<float>;
    float dx = std::cos(angle), dy = std::sin(angle);
    float wriggle = unit() - .5f, phase = 6.28f * unit();
    float grade = unit() * (kind == Landform::Fan || kind == Landform::Plateau ? .18f : .8f);
    float incision = (kind == Landform::Canyon || kind == Landform::Fan)
                         ? .35f + .65f * unit()
                         : .35f * unit();
    float elevation = kind == Landform::Coast ? 90.f * unit() :
                      kind == Landform::Ridge ? 1200.f + 3500.f * unit() : 200.f + 2100.f * unit();
    auto cond = omg::planet::terrainCondition(kind, dx, dy, grade, incision, elevation);
    Hillslope hill;
    Grid plane{};
    for (int i = 0; i < count; ++i) {
        float x = (i % width) - 4.5f, y = (i / width) - 4.5f;
        float u = x * dx + y * dy, v = y * dx - x * dy + wriggle;
        float bend = v + .38f * std::sin(.9f * u + phase);
        plane[i] = u * grade;
        float &bed = hill.bed[i];
        bed = plane[i] + .27f * (unit() - .5f);
        hill.soil[i] = .05f + unit() * .12f;
        switch (kind) {
        case Landform::Ridge:
            bed += 1.8f - .65f * std::abs(bend) -
                   1.6f * std::exp(-.45f * (u * u + (v - 2.f) * (v - 2.f)));
            break;
        case Landform::Canyon:
            bed += .35f * std::floor(u + 1.1f * std::sin(phase + v)) -
                   2.5f * incision * std::exp(-.8f * bend * bend);
            break;
        case Landform::Fan:
            hill.soil[i] += 1.25f * std::exp(-v * v / (7.f - u)) * (.7f - .06f * u);
            bed -= incision * std::exp(-bend * bend);
            break;
        case Landform::Plateau:
            bed += .35f * std::floor(2.f * std::sin(phase + .55f * x) + .45f * y);
            break;
        case Landform::Coast:
            bed += grade * std::tanh(2.f * u);
            hill.soil[i] += .45f * (1.f + std::sin(1.8f * v + .65f * u + phase));
            break;
        }
    }
    for (int step = 0; step < 18; ++step)
        hill.storm(.025f + .045f * unit(), phase);
    Example ex;
    ex.condition.assign(cond.begin(), cond.end());
    ex.target.resize(16 * 4);
    float mean = 0;
    for (int y = 1; y <= 8; ++y)
        for (int x = 1; x <= 8; ++x) {
            int i = y * width + x;
            int j = ((y - 1) / 2 * 4 + (x - 1) / 2) * 4;
            float sediment = hill.soil[i] + hill.load[i];
            float z = hill.bed[i] + sediment - plane[i];
            float exposure = std::exp(-4.f * sediment);
            ex.target[j] += .25f * z;
            ex.target[j + 1] += .25f * (2.f * exposure - 1.f);
            ex.target[j + 2] += .25f * (2.f * std::tanh(4.f * hill.scour[i]) - 1.f);
            ex.target[j + 3] += .25f * (2.f * std::tanh(2.f * sediment) - 1.f);
            mean += z / 64.f;
        }
    for (int j = 0; j < 16; ++j)
        ex.target[j * 4] -= mean;
    return ex;
}
} // namespace

int main() { return omg::train::run("terrain", 16, 0, make); }
