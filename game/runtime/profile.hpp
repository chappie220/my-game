#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace omg {
class FrameProfile {
  public:
    using Clock = std::chrono::steady_clock;
    explicit FrameProfile(const std::filesystem::path &path) : output_(path) {
        if (!output_)
            throw std::runtime_error("Cannot open profile: " + path.string());
        output_ << "frame,update_ms,draw_wall_ms,previous_gpu_ms\n";
    }

    void record(unsigned frame, Clock::time_point start, Clock::time_point submitted,
                Clock::time_point end, double previousGpuMs) {
        using Ms = std::chrono::duration<double, std::milli>;
        output_ << frame << ',' << Ms(submitted - start).count() << ',' << Ms(end - submitted).count()
                << ',' << previousGpuMs << '\n';
    }
    void finish() {
        output_.close();
        if (!output_)
            throw std::runtime_error("Writing frame profile failed");
    }

  private:
    std::ofstream output_;
};
} // namespace omg
