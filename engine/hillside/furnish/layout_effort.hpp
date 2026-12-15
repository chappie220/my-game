#pragma once

#include "layout.hpp"
#include "../model/resident_models.hpp"

namespace omg::layout {
inline void sample_furniture(dit::NetworkLease &network, const Room &room, std::uint64_t seed,
                             std::array<float, 648> &output) {
    const auto cond = condition(room);
    if (!dit::profile(dit::EffortScope::current()).heun) {
        network.sample(cond, seed, output);
        return;
    }
    struct Context {
        const Room &room;
        std::span<std::byte> scratch;
    } ctx{room, network.get().arena.projection_scratch()};
    network.sample(cond, seed, output, {&ctx, [](void *ptr, std::span<const float> x) {
        const auto &q = *static_cast<Context *>(ptr);
        // No spill to the heap. Each candidate recycles the same block after scoring.
        std::pmr::monotonic_buffer_resource storage(q.scratch.data(), q.scratch.size(),
                                                      std::pmr::null_memory_resource());
        auto projected = decode(q.room, x, &storage);
        return score_projected(q.room, projected, &storage).score;
    }});
}
}
