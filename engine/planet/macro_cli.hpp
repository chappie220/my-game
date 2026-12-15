#pragma once
#include "engine/planet/macro_field.hpp"
#include <array>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string_view>

namespace omg::planet {
// Missing flags on old commands and recipes retain their original worlds.
struct MacroRequest {
    std::optional<bool> enabled;
    std::optional<unsigned> effort;

    explicit operator bool() const { return enabled.has_value() || effort.has_value(); }
    MacroOptions options() const {
        return macroOptions(enabled.value_or(effort.has_value()) ? effort.value_or(3u) : 0u);
    }
    std::optional<MacroOptions> expected() const {
        if (effort || enabled==false) return options();
        return std::nullopt; // "on" alone accepts the saved positive tier.
    }
    void requireCompatible(MacroOptions saved) const {
        if (enabled == false) {
            if (saved.tier) throw std::invalid_argument("--planet-ai off conflicts with the saved world");
            return;
        }
        if (enabled == true && !saved.tier)
            throw std::invalid_argument("--planet-ai on conflicts with the saved world");
        if (effort && saved.tier != *effort)
            throw std::invalid_argument("--ai-effort conflicts with the saved planetary tier");
    }
};
inline void reportMacro(std::ostream& out,const Definition& world) {
    out << "Planet macro tier=" << world.macro.tier
        << " revision=" << world.macro.revision << " model=" << world.macro.model
        << " definition=" << world.key();
    if (world.field) {
        const auto &m=world.field->metrics;
        out << " nodes=" << m.nodes << " candidates=" << m.candidates
            << " winner=" << m.winner << " score=" << m.score
            << " macro_ms=" << m.milliseconds << " digest=" << m.digest;
    }
    out << '\n';
}
inline bool parsePlanetAi(std::string_view value) {
    if (value == "on") return true;
    if (value == "off") return false;
    throw std::invalid_argument("--planet-ai requires on or off");
}
inline unsigned parsePlanetTier(std::string_view value) {
    constexpr std::array<std::string_view, 5> names{"low","medium","high","very_high","ultra"};
    for (unsigned i=0;i<names.size();++i)
        if (value==names[i]) return i+1;
    throw std::invalid_argument("--ai-effort requires low, medium, high, very_high or ultra");
}
} // namespace omg::planet
