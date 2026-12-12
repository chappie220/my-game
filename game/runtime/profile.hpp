#pragma once

#include "engine/rhi/device.hpp"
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
        output_ << "frame,update_ms,draw_wall_ms,previous_gpu_ms,previous_shadow_ms,previous_pbr_ms,submit_"
                   "ms,mesh_upload_ms,scene_bytes,draws,visible,culled,frame_ms,device_local_bytes,uploads\n";
    }

    void record(unsigned frame, Clock::time_point start, Clock::time_point submitted, Clock::time_point end,
                const RenderStats &stats) {
        using Ms = std::chrono::duration<double, std::milli>;
        output_ << frame << ',' << Ms(submitted - start).count() << ',' << Ms(end - submitted).count()
                << ',' << stats.gpuMs << ',' << stats.shadowMs << ',' << stats.opaqueMs << ','
                << stats.submitMs << ',' << stats.uploadMs << ',' << stats.allocatedBytes << ','
                << stats.draws << ',' << stats.visible << ',' << stats.culled << ','
                << Ms(end - start).count() << ',' << stats.deviceLocalBytes << ',' << stats.uploads << '\n';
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
