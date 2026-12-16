#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace omg::dit {

inline constexpr std::size_t max_slots = 64, D = 128, L = 4, H = 4, steps = 12;
inline constexpr std::size_t tensors = 56;
using Condition = std::span<const float>;

enum class Effort { Low, Medium, High, VeryHigh, Ultra };
struct EffortProfile {
    std::size_t steps, candidates;
    bool heun;
};
[[nodiscard]] constexpr EffortProfile profile(Effort effort) noexcept {
    switch (effort) {
    case Effort::Low: return {4, 1, false};
    case Effort::Medium: return {8, 1, false};
    case Effort::VeryHigh: return {16, 2, true};
    case Effort::Ultra: return {24, 4, true};
    default: return {12, 1, false};
    }
}
inline constexpr std::array<std::string_view, 5> effort_names{
    "low", "medium", "high", "very_high", "ultra"};
// Synchronous callback: tensor is a temporary view into this inference's Arena.
// Return higher scores for better projected layouts; equal scores keep the first sample.
struct CandidateScorer {
    void *context{};
    double (*score)(void *, std::span<const float>){};
};

class Model;

// Preallocated at construction. Upper tiers reserve additional integration and projection storage.
// Use one arena per inference worker. Not shared concurrently.
class Arena {
  public:
    explicit Arena(const Model &, Effort = Effort::High);
    [[nodiscard]] std::size_t bytes() const noexcept { return pool_.size() * sizeof(float); }
    [[nodiscard]] std::span<std::byte> projection_scratch() noexcept { return projection_; }
    [[nodiscard]] std::size_t peak_bytes() const noexcept { return peak_ * sizeof(float); }

  private:
    friend class Model;
    std::vector<float> pool_;
    std::vector<std::byte> projection_;
    std::size_t peak_ = 0;
};

// Immutable after construction. Inference buffers are caller-owned and contiguous,
// in row-major [slots, features] order. Use distinct regions for traces and state.
class Model {
  public:
    [[nodiscard]] static Model load(const std::filesystem::path &);
    [[nodiscard]] static Model from_bytes(std::span<const std::byte>);
    [[nodiscard]] std::size_t width() const noexcept { return d_; }
    [[nodiscard]] std::size_t layers() const noexcept { return l_; }
    [[nodiscard]] std::size_t heads() const noexcept { return h_; }
    [[nodiscard]] std::size_t categories() const noexcept { return c_; }
    [[nodiscard]] std::size_t slots() const noexcept { return n_; }
    [[nodiscard]] std::size_t conditions() const noexcept { return k_; }
    [[nodiscard]] std::size_t features() const noexcept { return f_; }
    [[nodiscard]] std::size_t elements() const noexcept { return n_ * f_; }
    [[nodiscard]] std::size_t parameter_count() const noexcept { return weights_.size(); }

    // Optional hidden_trace shape [layers+1,slots,width], after embedding and each residual block.
    void forward(Arena &, Condition, double t, std::span<const float> input, std::span<float> velocity,
                 std::span<float> hidden_trace = {}) const;
    void noise(std::uint64_t seed, std::span<float> state) const;
    // A cond[7]==1: keep state[0] pure noise at step 0, lock slot 0 after each update.
    // Optional trajectory [13,slots,F], contains the initial state and all updates.
    void integrate(Arena &, Condition, std::span<float> state, std::span<float> trajectory = {}) const;
    void sample(Arena &, Condition, std::uint64_t seed, std::span<float> state,
                std::span<float> trajectory = {}) const;

    void sample_effort(Arena &, Condition, std::uint64_t seed, std::span<float> state,
                       Effort, CandidateScorer scorer = {}) const;

  private:
    void integrate_effort(Arena &, Condition, std::span<float> state, std::span<float> trajectory,
                          EffortProfile) const;
    Model() = default;
    std::size_t n_ = 0, c_ = 0, k_ = 0, f_ = 0;
    std::size_t d_ = D, l_ = L, h_ = H;
    bool house_ = false;
    friend class Arena;
    [[nodiscard]] std::size_t scratch() const noexcept {
        return k_ + 16 + 5 * d_ + 8 * n_ * d_; // condition/time, embedding, modulation, 8 working matrices
    }
    std::array<std::size_t, tensors> offsets_{};
    std::vector<float> weights_;
    [[nodiscard]] const float *w(std::size_t id) const noexcept { return weights_.data() + offsets_[id]; }
};
} // namespace omg::dit
