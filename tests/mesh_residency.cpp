#include "engine/platform/window.hpp"
#include "engine/renderer/frame.hpp"
#include "engine/rhi/device.hpp"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>

namespace {
using namespace omg;

// Put the visible corners at both ends of the vertex array and cross
// the 4 MiB staging boundary partway through a nonzero destination slice.
std::shared_ptr<const Mesh> tile(unsigned i) {
    auto mesh = std::make_shared<Mesh>();
    constexpr unsigned n = 2070;
    mesh->vertices.resize(n);
    float x = float(i % 8) * .25f - 1.f;
    float y = float(i / 8) * .5f - 1.f;
    glm::vec3 color{.1f + .1f * float(i % 8), .15f + .2f * float(i / 8), .08f};
    auto corner = [&](float dx, float dy) {
        return Vertex{{x + dx, y + dy, .5f}, {0.f, 0.f, 1.f}, color};
    };
    mesh->vertices[0] = corner(.01f, .01f);
    mesh->vertices[n - 3] = corner(.24f, .01f);
    mesh->vertices[n - 2] = corner(.24f, .49f);
    mesh->vertices[n - 1] = corner(.01f, .49f);
    mesh->indices = {0, n - 3, n - 2, 0, n - 2, n - 1};
    return mesh;
}

TEST(MeshResidency, WalkingCopiesAndReusesSlicesAcrossCompletedFrames) {
    auto tmp = (std::filesystem::temp_directory_path() / "omg-residency-XXXXXX").string();
    ASSERT_NE(mkdtemp(tmp.data()), nullptr);
    struct Cleanup {
        std::filesystem::path directory;
        ~Cleanup() {
            std::error_code ec;
            std::filesystem::remove_all(directory, ec);
        }
    } cleanup{tmp};
    Window window(241, 153, false, true);
    ASSERT_TRUE(window.headless());
    ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
    {
        Device device(window.native(), true, Presentation::Offscreen);
        Frame frame;
        frame.shadows = false;
        frame.orthographic = true;
        frame.eyeWorld = {0.f, 0.f, 5.f};
        frame.light.direction = {0.f, 0.f, 1.f};
        frame.light.intensity = 3.f;
        frame.sky = {0.f, 0.f, 1.f, -1.f};
        const auto path = cleanup.directory / "frame.ppm";
        auto capture = [&] {
            device.captureNext(path);
            EXPECT_TRUE(device.draw(frame));
            std::ifstream input(path, std::ios::binary);
            std::string result{std::istreambuf_iterator<char>(input), {}};
            input.close();
            EXPECT_TRUE(std::filesystem::remove(path));
            EXPECT_TRUE(result.starts_with("P6\n241 153\n255\n"));
            return result;
        };
        frame.setDepthPost(true);
        auto empty = capture();
        EXPECT_EQ(device.stats().meshBytes, 0u);
        auto baseline = device.stats().deviceLocalBytes;
        for (unsigned i = 0; i < 32; ++i)
            frame.draws.push_back({tile(i), 0, 6, true, false, glm::mat4(1.f), {}});
        // Warm dedicated buffers, then compare using the same render graph.
        frame.setDepthPost(false);
        ASSERT_TRUE(device.draw(frame));
        EXPECT_EQ(device.stats().uploads, 32u);
        frame.setDepthPost(true);
        auto reference = capture();
        EXPECT_EQ(device.stats().uploads, 0u);
        EXPECT_TRUE(reference != empty);
        for (auto &draw : frame.draws)
            draw.visible = false;
        ASSERT_TRUE(device.draw(frame));
        EXPECT_EQ(device.stats().meshBytes, 0u);
        for (auto &draw : frame.draws)
            draw.visible = true;
        EXPECT_TRUE(capture() == reference);
        EXPECT_EQ(device.stats().uploads, 32u);
        const auto packed = device.stats().meshBytes;
        EXPECT_GT(packed, 0u);
        EXPECT_EQ(device.stats().deviceLocalBytes, baseline + packed);
        // Drop the middle part of each three-mesh page. Retain the first
        // hidden part by lease only, then refill holes in reverse order.
        frame.residentMeshes.push_back(frame.draws[1].mesh);
        for (unsigned i = 1; i < 32; i += 3)
            frame.draws[i].visible = false;
        EXPECT_TRUE(capture() != reference);
        EXPECT_EQ(device.stats().uploads, 0u);
        EXPECT_EQ(device.stats().meshBytes, packed);
        frame.residentMeshes.clear();
        for (auto &draw : frame.draws)
            draw.visible = true;
        std::ranges::reverse(frame.draws);
        EXPECT_TRUE(capture() == reference);
        EXPECT_EQ(device.stats().uploads, 10u);
        EXPECT_EQ(device.stats().meshBytes, packed);
        frame.draws.clear();
        ASSERT_TRUE(device.draw(frame));
        EXPECT_EQ(device.stats().meshBytes, 0u);
        EXPECT_EQ(device.stats().deviceLocalBytes, baseline);
    }
    EXPECT_EQ(Device::validationErrors(), 0u);
}
} // namespace
