#include "engine/renderer/material.hpp"
#include <array>
#include <gtest/gtest.h>

#ifdef OMG_GRAPHICS_TESTS
#include "engine/platform/window.hpp"
#include "engine/renderer/frame.hpp"
#include "engine/renderer/reference_mesh.hpp"
#include "engine/rhi/device.hpp"
#include <cstdlib>
#include <fstream>
#endif

namespace {
using namespace omg;

TEST(TextureContract, DimensionsAndByteCount) {
    TextureImage image{2, 3, true, true, std::vector<std::uint8_t>(24)};
    EXPECT_NO_THROW(image.validate());
    image.rgba.pop_back();
    EXPECT_THROW(image.validate(), std::invalid_argument);
    image.rgba.resize(25);
    EXPECT_THROW(image.validate(), std::invalid_argument);
    for (auto invalid : {TextureImage{0, 1, false, false, {}}, TextureImage{1, 0, false, false, {}},
                         TextureImage{1u << 31, 1u << 31, false, false, {}}})
        EXPECT_THROW(invalid.validate(), std::invalid_argument);
}

using Pixel = std::array<std::uint8_t, 4>;
auto solid(Pixel color) {
    return std::make_shared<const TextureImage>(TextureImage{1, 1, false, true, {color.begin(), color.end()}});
}

TEST(TextureContract, ValidatesMapsAndCutoff) {
    Material m;
    EXPECT_NO_THROW(m.validate());
    m.albedoMap = solid({120, 45, 27, 255});
    m.normalMap = solid({128, 128, 255, 255});
    m.ormMap = solid({255, 175, 0, 89});
    m.alphaCutoff = 1.f;
    EXPECT_NO_THROW(m.validate());
    for (float value : {-.01f, 1.01f, std::numeric_limits<float>::quiet_NaN()}) {
        m.alphaCutoff = value;
        EXPECT_THROW(m.validate(), std::invalid_argument);
    }
    m.alphaCutoff = .5f;
    for (auto field : {&Material::albedoMap, &Material::normalMap, &Material::ormMap}) {
        auto invalid = m;
        invalid.*field = std::make_shared<const TextureImage>();
        EXPECT_THROW(invalid.validate(), std::invalid_argument);
    }
    m.normalMap = std::make_shared<const TextureImage>(TextureImage{1, 1, true, false, {0, 1, 2, 3}});
    EXPECT_THROW(m.validate(), std::invalid_argument);
}

#ifdef OMG_GRAPHICS_TESTS
constexpr unsigned size = 256;
struct Capture {
    std::vector<std::uint8_t> rgb;
    int at(unsigned x, unsigned channel = 0, unsigned y = size / 2) const {
        return rgb.at(3 * (y * size + x) + channel);
    }
};

struct TexturePipeline : testing::Test {
    Window window{size, size, false, true};
    std::unique_ptr<Device> device;
    Frame frame;
    std::filesystem::path folder;
    void SetUp() override {
        auto tmp = (std::filesystem::temp_directory_path() / "omg-material-XXXXXX").string();
        ASSERT_NE(mkdtemp(tmp.data()), nullptr);
        folder = tmp;
        device = std::make_unique<Device>(window.native(), true, Presentation::Offscreen);
        frame.orthographic = true;
        frame.eyeWorld = {0, 0, 1};
        frame.viewProjection = glm::orthoRH_ZO(-.032f,.032f,-.032f,.032f,.1f,2.f) *
                               glm::lookAtRH(frame.eyeWorld, glm::vec3(0), glm::vec3(0,1,0));
        frame.light = {{0,0,1}, frame.viewProjection, {1,1,1}, 2.f};
    }
    void TearDown() override {
        device.reset();
        EXPECT_EQ(Device::validationErrors(), 0u);
        if (!folder.empty()) std::filesystem::remove_all(folder);
    }
    Capture capture() {
        const auto path = folder / "readback.ppm";
        device->captureNext(path);
        if (!device->draw(frame)) throw std::runtime_error("offscreen draw skipped");
        std::ifstream input(path, std::ios::binary);
        std::string line;
        for (auto expected : {"P6", "256 256", "255"}) {
            std::getline(input, line);
            EXPECT_EQ(line, expected);
        }
        Capture pixels{std::vector<std::uint8_t>(size * size * 3)};
        if (!input.read(reinterpret_cast<char *>(pixels.rgb.data()), pixels.rgb.size()))
            throw std::runtime_error("incomplete texture test readback");
        return pixels;
    }
    void submit(std::shared_ptr<const Mesh> mesh, Material material, bool casts = false) {
        auto count = static_cast<std::uint32_t>(mesh->indices.size());
        frame.draws.push_back({mesh, 0, count, true, casts, glm::mat4(1), material});
    }
    static auto quad(float z, float tag = 0.f, float x = 0.f, float width = .064f) {
        auto mesh = std::make_shared<Mesh>();
        appendQuad(*mesh, {x,0,z}, {width,0,0}, {0,.064f,0}, 1);
        for (auto &v : mesh->vertices) v.metalRough.y = tag;
        mesh->finalize();
        return mesh;
    }
};

TEST_F(TexturePipeline, AddressModesAndTupleCapacity) {
    // The right quad clamps to blue. The left quad wraps into red.
    TextureImage stripe{2,1,false,false,{255,0,0,255, 0,0,255,255}};
    Material m;
    m.normalMap = solid({128,128,255,255});
    m.normalScale = 1.f;
    m.ormMap = solid({255,240,0,0});
    for (float x : {-.016f,.016f}) {
        auto mesh = quad(0,0,x,.032f);
        for (auto &v : mesh->vertices) v.uv.x += 1;
        m.albedoMap = std::make_shared<const TextureImage>(stripe);
        submit(mesh,m);
        stripe.clamp = true;
    }
    const auto split = capture();
    EXPECT_GT(split.at(32,0), split.at(32,2) + 60);
    EXPECT_GT(split.at(160,2), split.at(160,0) + 60);

    // Share 16 images across 128 sets, then replace the whole working set.
    // A duplicate tuple must still fit. A 129th distinct tuple must fail.
    auto mesh = quad(0,0,1);
    for (int round = 0; round < 2; ++round) {
        frame.draws.clear();
        std::array<std::shared_ptr<const TextureImage>,16> maps;
        for (auto &map : maps) map = solid({128,128,255,255});
        for (unsigned i = 0; i < 128; ++i) {
            m.albedoMap = maps[i % 8];
            m.normalMap = maps[8 + i / 8 % 4];
            m.ormMap = maps[12 + i / 32];
            submit(mesh,m);
        }
        submit(mesh,m);
        ASSERT_TRUE(device->draw(frame));
    }
    m.ormMap = solid({255,127,0,0});
    submit(mesh,m);
    EXPECT_THROW(device->draw(frame), std::length_error);
}

TEST_F(TexturePipeline, ThinStrandsHaveStableRootsAndGaps) {
    submit(quad(0), Material{{.32f,.32f,.32f}});
    auto bare = capture();
    Material hair;
    hair.alphaCutoff = .5f;
    hair.albedoMap = solid({225,20,15,106});
    submit(quad(.02f,6),hair);
    auto gap = capture();
    frame.draws.back().material.albedoMap = solid({225,20,15,124});
    auto root = capture();
    for (unsigned y = 16; y < 240; ++y) {
        EXPECT_EQ(gap.at(128,0,y), bare.at(128,0,y));
        EXPECT_GT(root.at(128,0,y), root.at(128,1,y)+60);
    }
}

TEST_F(TexturePipeline, MapsHashShadowAndEviction) {
    submit(quad(0), Material{{.32f,.32f,.32f}});
    const auto bare = capture();
    const auto baseline = device->stats().deviceLocalBytes;
    TextureImage stripes{63, 5, true, true, {}};
    for (unsigned i = 0; i < stripes.width * stripes.height; ++i) {
        const auto alpha = std::array<std::uint8_t,3>{0,115,255}[i % stripes.width / 21];
        stripes.rgba.insert(stripes.rgba.end(), {240,50,25,alpha});
    }
    Material card;
    card.alphaCutoff = .5f;
    card.albedoMap = std::make_shared<const TextureImage>(std::move(stripes));
    card.normalScale = 1.f;
    card.normalMap = solid({128,128,255,255});
    card.ormMap = solid({220,240,0,0});
    card.roughness = .9f;
    submit(quad(.02f,6),card,true);
    const auto visible = capture();
    EXPECT_EQ(visible.at(32), bare.at(32));
    EXPECT_GT(visible.at(220), visible.at(220,1) + 60);
    unsigned opaque = 0;
    for (unsigned y = 16; y < 240; ++y)
        opaque += visible.at(128,0,y) > visible.at(128,1,y) + 60;
    EXPECT_GT(opaque, 75u);
    EXPECT_LT(opaque, 150u);
    EXPECT_TRUE(capture().rgb == visible.rgb);
    auto &draw = frame.draws.back();
    draw.visible = false;
    const auto shadow = capture();
    EXPECT_EQ(shadow.at(32), bare.at(32));
    EXPECT_LT(shadow.at(220), bare.at(220) - 25);
    // PCF radius zero stores a binary result per pixel. Integrate both modes.
    int sum = 0;
    for (unsigned y = 16; y < 240; ++y) sum += shadow.at(128,0,y);
    EXPECT_GT(sum / 224, shadow.at(220) + 10);
    EXPECT_LT(sum / 224, shadow.at(32) - 10);

    draw.visible = true;
    draw.castsShadow = false;
    // Independent hash and LOD coverage should leave a quarter of this stripe.
    draw.coverage.upper = .5f;
    const auto fading = capture();
    unsigned surviving = 0;
    for (unsigned y = 16; y < 240; ++y)
        for (unsigned x = 110; x < 146; ++x)
            surviving += fading.at(x,0,y) > fading.at(x,1,y) + 60;
    EXPECT_NEAR(surviving / (224.f * 36.f), .25f, .04f);
    draw.coverage = {};
    draw.material.normalMap = solid({255,128,145,255});
    EXPECT_LT(capture().at(220), visible.at(220) - 20);
    draw.material = card;
    draw.material.ormMap = solid({0,240,0,0});
    frame.light.intensity = 0;
    const auto occluded = capture();
    draw.material = card;
    EXPECT_GT(capture().at(220), occluded.at(220) + 20);
    std::weak_ptr<const TextureImage> lease = card.albedoMap;
    card = {};
    frame.draws.pop_back();
    EXPECT_FALSE(lease.expired());
    ASSERT_TRUE(device->draw(frame));
    EXPECT_TRUE(lease.expired());
    EXPECT_EQ(device->stats().deviceLocalBytes, baseline);
}

TEST_F(TexturePipeline, SkinDiffusionIsSpectralAndBilateral) {
    frame.setDepthPost(true);
    frame.light.intensity = 0; // Isolate screen diffusion from wrapped direct lighting.
    auto sphere = std::make_shared<Mesh>(sphereMesh(64));
    for (auto &v : sphere->vertices) {
        v.metalRough.y = 4;
        v.albedo = glm::vec3(v.position.x > 0.f ? 1.f : .04f);
    }
    Material skin;
    skin.ormMap = solid({255,255,0,0});
    submit(sphere,skin);
    frame.draws.front().model = glm::scale(glm::mat4(1),glm::vec3(.025f));
    auto sharp = capture();
    skin.ormMap = solid({255,255,0,255});
    frame.draws.front().material = skin;
    auto soft = capture();
    EXPECT_GT(soft.at(122), sharp.at(122) + 3);
    EXPECT_LT(soft.at(134), sharp.at(134));
    EXPECT_EQ(soft.at(16), sharp.at(16));

    // A 2 mm gap in screen space is inside the red disk. At the same
    // distance only living tissue may contribute, never a non-skin emitter.
    frame.draws.clear();
    skin.ao = 0;
    skin.emissive = glm::vec3(.02f);
    submit(quad(0,4),skin);
    skin.emissive = glm::vec3(.8f);
    submit(quad(.0001f,4,.016f,.032f),skin);
    auto close = capture();
    auto &right = frame.draws.back();
    right.mesh = quad(.0001f,0,.016f,.032f);
    auto other = capture();
    right.mesh = quad(.009f,4,.016f,.032f);
    auto separated = capture();
    // The depth step also changes SSAO. Keep the occluder fixed and change
    // only its emission to isolate cross-silhouette light transport.
    right.material.emissive = glm::vec3(.02f);
    auto dark = capture();
    EXPECT_GT(close.at(121), close.at(121,1));
    EXPECT_GT(close.at(121,1), close.at(121,2));
    EXPECT_GT(close.at(121), other.at(121) + 8);
    EXPECT_NEAR(other.at(121), other.at(80), 1);
    EXPECT_GT(separated.at(148), dark.at(148) + 80);
    for (unsigned x = 112; x < 128; ++x)
        EXPECT_EQ(separated.at(x), dark.at(x));
}
#endif
} // namespace
