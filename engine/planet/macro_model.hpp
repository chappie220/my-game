#pragma once
#include <array>
#include <cstdint>
#include <filesystem>

namespace omg::planet::macro {
// relief, coast, |latitude|, moisture, slope, ridges, river, access
using Features = std::array<float, 8>;
// relief residual, moisture residual, suitability
using Prediction = std::array<float, 3>;
class Model {
public:
    static Model embedded() noexcept;
    static Model load(const std::filesystem::path&);
    Prediction infer(Features) const noexcept;
    std::uint64_t id() const noexcept;
    static constexpr unsigned coefficientCount = 195;
private:
    std::array<float, coefficientCount> weights_{};
};
}
