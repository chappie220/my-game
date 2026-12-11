#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace omg {
// Each resource bit represents a single version written by exactly one pass.
enum class PassId { Triangle, Shadow, Opaque };
enum RenderResource : std::uint32_t { Color = 1, Depth = 2, ShadowMap = 4 };
struct PassDescription {
    PassId id;
    std::uint32_t reads;
    std::uint32_t writes;
};

class RenderGraph {
  public:
    explicit RenderGraph(std::span<const PassDescription> passes) {
        if (passes.empty() || passes.size() > order_.size())
            throw std::invalid_argument("render graph capacity");
        std::uint32_t allWrites = 0;
        for (auto pass : passes) {
            if (!pass.writes || (pass.writes & allWrites))
                throw std::invalid_argument("render resource needs one producer");
            allWrites |= pass.writes;
        }
        std::uint32_t ready = 0;
        while (count_ < passes.size()) {
            auto previous = count_;
            for (auto pass : passes) {
                if ((pass.reads & ~ready) || (pass.writes & ready))
                    continue;
                order_[count_++] = pass.id;
                ready |= pass.writes;
            }
            if (previous == count_)
                throw std::invalid_argument("unresolved render dependency");
        }
    }
    std::span<const PassId> executionOrder() const { return {order_.data(), count_}; }

  private:
    std::array<PassId, 3> order_{};
    std::size_t count_{};
};

inline RenderGraph makeSceneGraph(bool triangle) {
    constexpr std::array scene{PassDescription{PassId::Opaque, ShadowMap, Color | Depth},
                               PassDescription{PassId::Shadow, 0, ShadowMap}};
    constexpr std::array calibration{PassDescription{PassId::Triangle, 0, Color}};
    return triangle ? RenderGraph{calibration} : RenderGraph{scene};
}
} // namespace omg
