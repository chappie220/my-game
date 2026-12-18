#pragma once

#include "engine/planet/types.hpp"
#include "engine/planet/macro_model.hpp"
#include <array>

namespace omg::planet {
// Resolved once when a world is created or its recipe is loaded. A fixed
// cube lattice uses world-unit directions and the same border knots on both
// sides of every face. Neither LOD nor camera position can change its winner.
struct MacroSample { float meters{}, moisture{}, suitability{}; };
struct MacroMetrics {
    unsigned nodes{}, winner{}, candidates{};
    double score{}, milliseconds{};
    std::uint64_t digest{};
};
struct MacroField {
    static constexpr unsigned cap=32;
    MacroOptions options{};
    std::uint64_t seed{};
    unsigned intervals{};
    std::array<MacroSample,6*(cap+1)*(cap+1)> samples{};
    MacroMetrics metrics{};
    MacroSample at(glm::dvec3 unit) const noexcept;
};
MacroOptions macroOptions(unsigned tier);
void validateMacro(MacroOptions);
void prepareMacro(Definition&);
// No heap allocation in grid inference, ranking or selection; destination
// and scratch storage are bounded independently of world/region resolution.
void buildMacro(const Definition&,MacroField&);
macro::Features macroInputs(const Definition&,glm::dvec3 unit);
} // namespace omg::planet
