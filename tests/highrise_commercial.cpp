// Raw network checks. Unlike the floor projection tests there is no repair or fallback here.
#include "engine/highrise/commercial.hpp"
#include "engine/hillside/model/dit.hpp"
#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

namespace {
using namespace omg::highrise::commercial;

void require(bool condition, const char *reason) {
    if (!condition)
        throw std::runtime_error(reason);
}

template <class Action> void reject(Action f) {
    try {
        f();
    } catch (const std::invalid_argument &) {
        return;
    }
    throw std::runtime_error("bad condition accepted");
}

void check_abi() {
    reject([] { (void)condition(Room::Lobby, 0, 9); });
    reject([] { (void)condition(Room::Lobby, 11, 9, 0., -1., 1., 1.); });
    reject([] { (void)condition(Room::Lobby, 11, 9, 1.25, 0.); });
    reject([] { (void)condition(static_cast<Room>(6), 11, 9); });
    reject([] { (void)decode({}); });
    constexpr std::array<float, 28> expected{.75f, .5f, .25f, -1, 0, 1, 1.5f, 2.f / 3,
                                             0, 2, 0, 0, 0, 0, 0, 0, .25f, -1, 0, 1};
    require(condition(Room::OfficeOpen, 9, 6, .25) == expected, "condition layout mismatch");
    auto retail = expected;
    retail[9] = -2;
    require(condition(Room::ConvenienceStore, 9, 6, .25) == retail, "store condition mismatch");
    retail[9] = 0;
    retail[8] = -2;
    for (int i = 0; i < 4; ++i)
        std::swap(retail[12+i], retail[16+i]);
    require(condition(Room::Cafe, 9, 6, .25) == retail, "cafe condition mismatch");
    std::array<float, slots * features> x{};
    for (int i : {1, 2}) {
        auto *s = x.data() + i * features;
        s[i] = 2;
        s[8] = -1.25f;
        s[9] = .5f;
        s[10] = -3;
        s[11] = 4;
        s[16] = 1;
    }
    auto r = decode(x);
    require(r[0].category == 1 && r[1].category == 2 && r[2].exists == 0 &&
                r[0].x == -1 && r[0].y == .5f && r[0].fx == -.6f && r[0].fy == .8f,
            "invalid proposal decoding");
}

void verify(const char *path, const char *output, unsigned seeds) {
    const auto model = omg::dit::Model::load(path);
    require(model.slots() == slots && model.features() == features && model.conditions() == conditions &&
                model.categories() == categories, "commercial profile mismatch");
    omg::dit::Arena arena(model);
    std::array<float, slots * features> x{};
    std::array<float, slots * features * (1 + omg::dit::steps)> states{};
    std::ofstream out;
    if (output)
        out.open(output, std::ios::binary);
    constexpr std::array<int, 6> wanted{RECEPTION_DESK, WORKSTATION_4X, MEETING_TABLE_6X,
                                        PANTRY_COUNTER, COFFEE_BAR_COUNTER, CHECKOUT_COUNTER};
    for (int i = 0; i < 6; ++i) {
        unsigned pass = 0, total = 0, retail_sets = 0;
        for (unsigned j = 0; j < seeds; ++j) {
            const auto seed = (0x9e3779b97f4a7c15ULL * j) ^ 4ULL;
            const auto room = static_cast<Room>(i);
            const auto cond = i < 4 ? condition(room, 11, 9.1, 0, j & 1 ? 1 : -1, 0, j & 1 ? -1 : 1)
                                    : condition(room, 9.24, 7.51, -.60 / 4.62);
            model.sample(arena, cond, seed, x, states);
            if (output) {
                for (const auto v : states) {
                    const auto u = std::bit_cast<std::uint32_t>(v);
                    for (unsigned k = 0; k < 4; ++k)
                        out.put(static_cast<char>((u >> (k * 8)) & 255));
                }
                require(out.good(), "failed to write trajectory");
            }
            const auto p = decode(x);
            std::array<int, categories> counts{};
            for (const Proposal &item : p)
                if (item.exists > 0)
                    ++counts[item.category];
            const int count = counts[wanted[i]];
            total += count;
            if (i >= 4 && counts[0] == 1 && counts[1] >= (room == Room::Cafe ? 3 : 2) &&
                counts[1] <= 3 && counts[2] == 1 && counts[3] == 1 && !counts[4] && !counts[6] && !counts[7])
                ++retail_sets;
            if (count == (i == 1 ? 4 : 1))
                ++pass;
        }
        std::cout << "room=" << i << " target_category=" << wanted[i] << " raw_count=" << total
                  << " exact_cluster_count=" << pass << "/" << seeds << '\n';
        require(pass * 4 >= 3 * seeds, "raw class-conditioned cluster regression");
        if (i >= 4) {
            std::cout << "room=" << i << " raw_complete_retail_groups=" << retail_sets << "/" << seeds << '\n';
            require(retail_sets * 4 >= 3 * seeds, "raw retail group count regression");
        }
    }
    require(arena.peak_bytes() == arena.bytes() && arena.bytes() <= 103660, "scratch budget exceeded");
    std::cout << "commercial semantics PASS, arena=" << arena.bytes() << '\n';
}
} // namespace

int main(int argc, char **argv) {
    try {
        require(argc >= 2 && argc <= 4, "commercial_tests model.bin [raw-trace-file] [seeds]");
        check_abi();
        const auto n = argc == 4 ? std::stoul(argv[3]) : 4UL;
        require(n >= 1 && n <= 256, "invalid seed count");
        verify(argv[1], argc >= 3 ? argv[2] : nullptr, static_cast<unsigned>(n));
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
