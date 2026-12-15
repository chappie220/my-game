#pragma once

#include "housing_plan.hpp"
#include "model/resident_models.hpp"

namespace omg::home {
inline void sample_plan(dit::NetworkLease &network, const Cond &cond, std::uint64_t seed,
                        std::array<float,112> &output, Program program, const House *ground = nullptr) {
    if (!dit::profile(dit::EffortScope::current()).heun) {
        network.sample(cond, seed, output);
        return;
    }
    auto &projection = network.get().floorProjection.value();
    if (ground) {
        projection.floor[0] = ground->floor[0];
        projection.floor[1].outer = ground->floor[1].outer;
        projection.core = ground->core;
        projection.terrace = ground->terrace;
    }
    struct Candidate {
        Program programme;
        bool upper;
        House &projected;
    } candidate{program, ground != nullptr, projection};
    network.sample(cond, seed, output, {&candidate, [](void *ptr, std::span<const float> x) {
        auto &q = *static_cast<Candidate *>(ptr);
        if (q.upper)
            project_upper(q.projected, x);
        else
            project_ground(q.programme, x, q.projected);
        const auto &f = q.projected.floor[q.upper ? 1 : 0];
        return 100. - 10. * f.rms_m - 2. * f.activated - f.retyped - 0.15 * f.tree_cost;
    }});
}
}
