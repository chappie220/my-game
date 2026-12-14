// Cross-platform raw witness for the model (all 13 stages, 3 seeds).
#include "engine/hillside/model/dit.hpp"
#include <array>
#include <bit>
#include <cstdint>
#include <fstream>
#include <vector>
int main(int n, char **a) {
    if (n != 3)
        return 2;
    const auto m = omg::dit::Model::load(a[1]);
    omg::dit::Arena arena(m);
    const std::array<float, 16> upper{.525f, .36f,         0,           -1, 0,  1, .55f, 1, .15f,
                                      .36f,  2.4f / 10.5f, 3.2f / 7.2f, 0,  -1, 0, -1};
    const std::array<float, 16> lower{.525f, .45f, -.56f, -1, 0, 1, .6f, 0, 0, 0, 0, 0, 0, 0, 0, -1};
    std::array<float, 35> interior{.60f, .54f, .285f, -1, -.6f, 1, 0, 1, .65f, 1, 0, -1, 1};
    interior[24] = 1;
    std::vector<omg::dit::Condition> tests;
    if (m.conditions() == 16)
        tests = {upper, lower};
    else if (m.conditions() == 35)
        tests = {interior};
    else
        return 3;
    std::vector<float> x(m.elements()), states(13 * m.elements());
    std::ofstream out(a[2], std::ios::binary);
    for (const auto cond : tests)
        for (const auto seed : std::array<std::uint64_t, 3>{0, 726309, 0xf001122334455667ULL}) {
            m.sample(arena, cond, seed, x, states);
            for (float v : states) {
                const auto u = std::bit_cast<std::uint32_t>(v);
                for (unsigned i = 0; i < 4; ++i)
                    out.put(static_cast<char>((u >> (i * 8)) & 255u));
            }
        }
    return out ? 0 : 1;
}
