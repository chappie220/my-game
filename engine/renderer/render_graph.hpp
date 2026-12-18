#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace omg {
// Each bit is one immutable version. New versions may use additional one-bit IDs.
enum class PassId { Triangle, Shadow, Opaque, Tone };
enum RenderResource : std::uint32_t { Color = 1, Depth = 2, ShadowMap = 4, Hdr = 8, SkinSpecular = 16 };
enum class GraphAccess { Undefined, DepthWrite, ColorWrite, Sampled };
// Each class denotes one exact format, extent, usage and sample count.
enum class GraphImage { Display, WindowDepth, ShadowDepth, WindowHdr };
struct ResourceDescription {
    RenderResource resource;
    GraphImage image;
    GraphAccess imported = GraphAccess::Undefined;
};
inline constexpr std::array sceneResources{ResourceDescription{Color, GraphImage::Display},
                                           ResourceDescription{Depth, GraphImage::WindowDepth},
                                           ResourceDescription{ShadowMap, GraphImage::ShadowDepth},
                                           ResourceDescription{Hdr, GraphImage::WindowHdr},
                                           ResourceDescription{SkinSpecular, GraphImage::WindowHdr}};

struct PassDescription {
    PassId id;
    std::uint32_t reads;
    std::uint32_t writes;
    bool sideEffect = false;
};
struct GraphTransition {
    RenderResource resource;
    GraphAccess before, after;
};
struct ResourceLifetime {
    std::size_t first, last, slot;
};

class RenderGraph {
    std::vector<PassId> order_;
    std::unordered_map<PassId, std::vector<GraphTransition>> transitions_;
    std::unordered_map<RenderResource, ResourceLifetime> lifetimes_;
    std::vector<PassDescription> live_;

    template <class F> static void each(std::uint32_t mask, F visit) {
        while (mask) {
            visit(static_cast<RenderResource>(mask & (0u - mask)));
            mask &= mask - 1;
        }
    }

    // Validate the whole DAG, including unreachable branches, before pruning it.
    void sort(std::span<const PassDescription> passes, std::uint32_t declared, std::uint32_t imports,
              std::uint32_t outputs) {
        using Index = std::size_t;
        std::unordered_map<RenderResource, Index> writer;
        std::vector<std::vector<Index>> readers(passes.size());
        std::vector<Index> pending(passes.size()), ready;
        for (Index i = 0; i < passes.size(); ++i) {
            const auto &p = passes[i];
            if (!transitions_.try_emplace(p.id).second || (!p.writes && !p.sideEffect))
                throw std::invalid_argument("duplicate or empty render pass");
            if (((p.reads | p.writes) & ~declared) || (p.writes & (p.reads | imports)))
                throw std::invalid_argument("undeclared image or conflicting use");
            each(p.writes, [&](auto r) {
                if (!writer.emplace(r, i).second)
                    throw std::invalid_argument("multiple producers for image version");
            });
        }
        each(outputs, [&](auto r) {
            if (!writer.contains(r))
                throw std::invalid_argument("missing graph output");
        });
        for (Index i = 0; i < passes.size(); ++i) {
            each(passes[i].reads & ~imports, [&](auto r) {
                if (!writer.contains(r))
                    throw std::invalid_argument("missing image producer");
                readers[writer.at(r)].push_back(i);
                ++pending[i];
            });
            if (!pending[i])
                ready.push_back(i);
        }
        for (Index i = 0; i < ready.size(); ++i)
            for (auto consumer : readers[ready[i]])
                if (!--pending[consumer])
                    ready.push_back(consumer);
        if (ready.size() != passes.size())
            throw std::invalid_argument("cycle in render graph");
        auto needed = outputs;
        for (auto it = ready.rbegin(); it != ready.rend(); ++it) {
            auto p = passes[*it];
            if (!outputs || p.sideEffect || (p.writes & needed)) {
                live_.push_back(p);
                needed |= p.reads;
            } else {
                transitions_.erase(p.id);
            }
        }
        std::reverse(live_.begin(), live_.end());
    }

    void schedule(const std::unordered_map<RenderResource, ResourceDescription> &resources,
                  std::uint32_t outputs) {
        for (std::size_t i = 0; i < live_.size(); ++i) {
            auto p = live_[i];
            order_.push_back(p.id);
            each(p.reads | p.writes, [&](auto r) {
                lifetimes_.try_emplace(r, ResourceLifetime{i, i, 0}).first->second.last = i;
            });
        }

        struct Slot {
            GraphImage image;
            std::size_t last;
            GraphAccess access;
            bool reusable;
        };
        std::vector<Slot> slots;
        for (std::size_t i = 0; i < live_.size(); ++i) {
            auto p = live_[i];
            each(p.reads | p.writes, [&](auto r) {
                const auto &desc = resources.at(r);
                auto &life = lifetimes_.at(r);
                if (life.first == i) {
                    bool transient = desc.imported == GraphAccess::Undefined &&
                                     desc.image != GraphImage::Display && !(outputs & r);
                    life.slot = slots.size();
                    if (transient) {
                        for (std::size_t j = 0; j < slots.size(); ++j) {
                            const auto &slot = slots[j];
                            if (slot.reusable && slot.last < i && slot.image == desc.image) {
                                life.slot = j;
                                break;
                            }
                        }
                    }
                    if (life.slot == slots.size())
                        slots.push_back({desc.image, life.last, desc.imported, transient});
                    else
                        slots[life.slot].last = life.last;
                }
                auto &state = slots[life.slot].access;
                bool depth = desc.image == GraphImage::ShadowDepth || desc.image == GraphImage::WindowDepth;
                auto next = (p.reads & r) ? GraphAccess::Sampled
                            : depth       ? GraphAccess::DepthWrite
                                          : GraphAccess::ColorWrite;
                // Reusing one physical image also requires ordering write-after-write.
                if (state != next || next != GraphAccess::Sampled)
                    transitions_.at(p.id).push_back({r, state, next});
                state = next;
            });
        }
    }

  public:
    // A zero output mask retains all passes for callers without explicit exports.
    explicit RenderGraph(std::span<const PassDescription> passes,
                         std::span<const ResourceDescription> declarations = sceneResources,
                         std::uint32_t outputs = 0) {
        if (passes.empty())
            throw std::invalid_argument("empty render graph");
        std::unordered_map<RenderResource, ResourceDescription> resources;
        std::uint32_t declared = 0, imports = 0;
        for (auto desc : declarations) {
            if (!std::has_single_bit(std::uint32_t(desc.resource)) ||
                !resources.emplace(desc.resource, desc).second)
                throw std::invalid_argument("invalid image version");
            declared |= desc.resource;
            if (desc.imported != GraphAccess::Undefined)
                imports |= desc.resource;
        }
        sort(passes, declared, imports, outputs);
        schedule(resources, outputs);
    }
    std::span<const PassId> executionOrder() const { return order_; }
    std::span<const GraphTransition> transitions(PassId pass) const { return transitions_.at(pass); }
    ResourceLifetime lifetime(RenderResource r) const { return lifetimes_.at(r); }
    bool reads(PassId pass, RenderResource resource) const {
        return std::ranges::any_of(live_, [&](const auto &p) {
            return p.id == pass && (p.reads & resource);
        });
    }

    std::string dot() const {
        std::string result = "digraph RenderGraph {\n";
        for (auto p : live_) {
            const auto node = "p" + std::to_string(static_cast<unsigned>(p.id));
            std::string label;
            switch (p.id) {
            case PassId::Triangle:
                label = "Triangle";
                break;
            case PassId::Shadow:
                label = "Shadow";
                break;
            case PassId::Opaque:
                label = "Opaque";
                break;
            case PassId::Tone:
                label = "Tone";
                break;
            default:
                label = node;
                break;
            }
            result += node + " [shape=box,label=\"" + label + "\"];\n";
            each(p.reads | p.writes, [&](auto r) {
                auto id = "r" + std::to_string(r);
                auto life = lifetime(r);
                if (order_[life.first] == p.id)
                    result += id + " [label=\"" + id + " [" + std::to_string(life.first) + "," +
                              std::to_string(life.last) + "] slot " + std::to_string(life.slot) + "\"];\n";
                result += (p.reads & r ? id + " -> " + node : node + " -> " + id) + ";\n";
            });
        }
        return result + "}\n";
    }
};

inline RenderGraph makeSceneGraph(bool triangle, bool depthPost = false) {
    const std::uint32_t inputs = Hdr | (depthPost ? std::uint32_t(Depth | SkinSpecular) : 0u);
    const std::array scene{PassDescription{PassId::Tone, inputs, Color},
                           PassDescription{PassId::Opaque, ShadowMap, Hdr | SkinSpecular | Depth},
                           PassDescription{PassId::Shadow, 0, ShadowMap}};
    constexpr std::array calibration{PassDescription{PassId::Triangle, 0, Color}};
    return triangle ? RenderGraph{calibration, sceneResources, Color}
                    : RenderGraph{scene, sceneResources, Color};
}
} // namespace omg
