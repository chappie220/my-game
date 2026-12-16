#include "engine/diffusion/dit.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <gtest/gtest.h>
#include "heap_probe.hpp"

namespace {
using namespace omg::dit;
using Vec = std::vector<float>;
const auto folder = std::filesystem::path(OMG_DIFFUSION_ASSETS) / OMG_DOMAIN;
const auto weights = folder / (OMG_DOMAIN "_fp16.bin");

TEST(DiffusionModel, GoldenAndArena) {
    const auto m = Model::load(weights);
    ASSERT_EQ(m.width(), 32u);
    ASSERT_EQ(m.layers(), 1u);
    ASSERT_EQ(m.heads(), 2u);
    ASSERT_LE(std::filesystem::file_size(weights), 2u << 20);
    std::ifstream in(folder / "golden_fp16.bin", std::ios::binary);
    in.exceptions(std::ios::badbit | std::ios::failbit);
    auto word = [&] {
        uint32_t v = 0;
        for (unsigned k = 0; k < 4; ++k)
            v |= uint32_t(in.get()) << (8*k);
        return v;
    };
    auto read = [&](size_t count) {
        Vec result(count);
        for (float &v : result)
            v = std::bit_cast<float>(word());
        return result;
    };
    char magic[8];
    in.read(magic, 8);
    ASSERT_EQ(std::string_view(magic, 8), "OMGGLD03");
    ASSERT_EQ(word(), 3u);
    ASSERT_EQ(word(), m.categories());
    uint64_t seed = word();
    seed |= uint64_t(word()) << 32;
    const auto c = read(m.conditions());
    const auto t = std::bit_cast<float>(word());
    const auto x = read(m.elements());
    const auto hidden = read((m.layers()+1)*m.width()*m.slots());
    const auto velocity = read(m.elements());
    const auto path = read((steps+1)*m.elements());
    EXPECT_EQ(in.peek(), EOF);

    Arena arena(m, Effort::Ultra);
    Vec h(hidden.size()), v(velocity.size()), state(m.elements()), trace(path.size());
    {
        probe::Window window;
        m.forward(arena, c, t, x, v, h);
        m.sample(arena, c, seed, state, trace);
        m.sample_effort(arena, c, seed, state, Effort::Ultra,
                        {nullptr, [](void *, std::span<const float> y) { return double(y.front()); }});
    }
    EXPECT_EQ(probe::cpp_calls, 0u);
    EXPECT_EQ(probe::c_calls, 0u);
    const CandidateScorer broken{nullptr, [](void *, std::span<const float>) {
        return std::numeric_limits<double>::quiet_NaN();
    }};
    EXPECT_THROW(m.sample_effort(arena, c, seed, state, Effort::VeryHigh, broken), std::invalid_argument);
    EXPECT_EQ(arena.peak_bytes(), arena.bytes());
    EXPECT_EQ(std::memcmp(h.data(), hidden.data(), h.size()*sizeof(float)), 0);
    EXPECT_EQ(std::memcmp(v.data(), velocity.data(), v.size()*sizeof(float)), 0);
    EXPECT_EQ(std::memcmp(trace.data(), path.data(), trace.size()*sizeof(float)), 0);
}

TEST(DiffusionModel, MaximumSlotsWithExtendedPositionTable) {
    // Grow only the learned positions. Leave the other tensor offsets unchanged.
    std::ifstream in(weights, std::ios::binary);
    std::vector<std::byte> data(std::filesystem::file_size(weights));
    ASSERT_TRUE(in.read(reinterpret_cast<char *>(data.data()), data.size()));
    auto put = [&](size_t offset, size_t value) {
        for (unsigned j = 0; j < 4; ++j)
            data[offset+j] = std::byte(value >> (8*j));
    };
    const auto original = Model::from_bytes(data);
    const auto size = max_slots * original.width();
    constexpr auto position = 56 + 2*24;
    put(16, max_slots);
    put(position+8, size);
    put(position+16, data.size());
    data.resize(data.size()+size*2);
    put(40, data.size());
    const auto model = Model::from_bytes(data);
    ASSERT_EQ(model.slots(), 64u);
    Arena arena(model);
    Vec c(model.conditions()), x(model.elements());
    model.sample_effort(arena, c, 74821, x, Effort::Low);
    EXPECT_TRUE(std::ranges::all_of(x, [](float v) { return std::isfinite(v); }));
}

TEST(DiffusionModel, RejectsBadHeaderExtentsAndNonFinite) {
    std::ifstream in(weights, std::ios::binary);
    std::vector<std::byte> data(std::filesystem::file_size(weights));
    ASSERT_TRUE(in.read(reinterpret_cast<char *>(data.data()), data.size()));
    for (unsigned offset : {0, 8, 12, 16, 20, 24, 28, 32, 36, 40, 48, 52, 56, 60, 64, 68, 72}) {
        auto copy = data;
        copy[offset] = std::byte{255};
        EXPECT_THROW(auto invalid = Model::from_bytes(copy), std::invalid_argument) << offset;
    }
    data.back() = std::byte{0x7c};
    EXPECT_THROW(auto invalid = Model::from_bytes(data), std::invalid_argument);
    for (unsigned size : {47, 48, 55, 56, 535})
        EXPECT_THROW(auto invalid = Model::from_bytes(std::span(data).first(size)), std::invalid_argument);
}
} // namespace
