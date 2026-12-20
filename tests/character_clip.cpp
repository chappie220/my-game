#include "engine/resources/gltf_character.hpp"

#include <bit>
#include <fstream>
#include <gtest/gtest.h>
#include <limits>
#include <random>

namespace {
using namespace omg::animation;

// One GLB usable both as a mesh with embedded animation and as an external
// clip library. Child precedes its parent, time starts at 1 s and dt is 2 s.
const std::string document = R"({
 "asset":{"version":"2.0"},
 "nodes":[{"name":"mixamorig:Hips","translation":[0,1,0]},
          {"children":[0],"matrix":[2,0,0,0, 0,2,0,0, 0,0,2,0, 0,1,0,1]},
          {"mesh":0}],
 "meshes":[{"primitives":[{"attributes":{"POSITION":5}}]}],
 "skins":[{"skeleton":1,"joints":[0],"inverseBindMatrices":4}],
 "animations":[{"name":"stride","channels":[
    {"sampler":0,"target":{"node":0,"path":"translation"}},
    {"sampler":1,"target":{"node":0,"path":"rotation"}},
    {"sampler":2,"target":{"node":0,"path":"scale"}}],
    "samplers":[{"input":0,"output":1,"interpolation":"CUBICSPLINE"},
                {"input":0,"output":2},
                {"input":0,"output":3,"interpolation":"STEP"}]}],
 "buffers":[{"byteLength":236}],
 "bufferViews":[{"buffer":0,"byteLength":236}],
 "accessors":[
    {"bufferView":0,"type":"SCALAR","componentType":5126,"count":2,"min":[1],"max":[3]},
    {"bufferView":0,"type":"VEC3","componentType":5126,"count":6,"byteOffset":8},
    {"bufferView":0,"type":"VEC4","componentType":5126,"count":2,"byteOffset":80},
    {"bufferView":0,"type":"VEC3","componentType":5126,"count":2,"byteOffset":112},
    {"bufferView":0,"type":"MAT4","componentType":5126,"count":1,"byteOffset":136},
    {"bufferView":0,"type":"VEC3","componentType":5126,"count":3,"byteOffset":200,
     "min":[0,0,0],"max":[1,1,0]}]
})";
const std::vector<float> data{
    1,3,
    0,0,0, 0,1,0, 2,0,0, 0,0,0, 4,1,0, 0,0,0,
    0,0,0,1, 0,0,-.8660254f,-.5f,
    1,1,1, 2,2,2,
    .5f,0,0,0, 0,.5f,0,0, 0,0,.5f,0, 0,-1.5f,0,1,
    0,0,0, 1,0,0, 0,1,0
};

struct Glb {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
                                ("omg-clip-" + std::to_string(std::random_device{}()) + ".glb");
    ~Glb() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    void write(std::string json = document, const std::vector<float>& bin = data) const {
        while (json.size() % 4) json += ' ';
        std::ofstream f(path, std::ios::binary);
        f.exceptions(std::ios::failbit | std::ios::badbit);
        auto word = [&](std::uint32_t n) {
            for (int i = 0; i < 32; i += 8) f.put(char((n >> i) & 255));
        };
        word(0x46546c67);
        word(2);
        word(std::uint32_t(28 + json.size() + 4 * bin.size()));
        word(std::uint32_t(json.size()));
        word(0x4e4f534a);
        f << json;
        word(std::uint32_t(4 * bin.size()));
        word(0x004e4942);
        for (float value : bin) word(std::bit_cast<std::uint32_t>(value));
    }
};

TEST(CharacterAnimationClip, HierarchyEmbeddedAndStandalone) {
    Glb file;
    file.write();
    const auto character = omg::loadGltfCharacter(file.path);
    EXPECT_EQ(character.jointOrigins.at(0), glm::vec3(0,3,0));
    const auto& lib = character.library;
    EXPECT_EQ(lib.nodes[0].name, "mixamorig:Hips");
    EXPECT_EQ(lib.nodes[0].parent, 1);
    EXPECT_EQ(lib.nodes[1].rest.scale, glm::vec3(2));
    EXPECT_EQ(lib.order.front(), 1u);
    EXPECT_EQ(lib.joints.at(0), 0u);
    EXPECT_FLOAT_EQ(lib.inverseBindMatrices.at(0)[3].y, -1.5f);
    auto external = document;
    const auto extra = external.find(",\n          {\"mesh\"");
    external.replace(extra, external.find("\"animations\"") - extra, "],");
    file.write(external);
    const auto clips = loadLibrary(file.path);
    EXPECT_TRUE(clips.joints.empty());
    EXPECT_EQ(clips.clips.at(0).channels.size(), 3u);
    EXPECT_EQ(clips.clips[0].channels[0].values, lib.clips.at(0).channels[0].values);
}

TEST(CharacterAnimationClip, ShortestArcCubicDerivativeAndStep) {
    Glb file;
    file.write();
    const auto library = loadLibrary(file.path);
    const auto& clip = library.clips.at(0);
    EXPECT_EQ(clip.name, "stride");
    EXPECT_EQ(clip.duration, 3.f);
    std::vector<Transform> pose;
    for (const auto& node : library.nodes) pose.push_back(node.rest);
    sample(clip, 0, pose);
    EXPECT_EQ(pose[0], library.nodes[0].rest);
    sample(clip, 2, pose);
    EXPECT_NEAR(pose[0].translation.x, 2.5f, 1.e-6f);
    EXPECT_NEAR(pose[0].rotation.z, .5f, 1.e-6f);
    EXPECT_NEAR(pose[0].rotation.w, .8660254f, 1.e-6f);
    EXPECT_EQ(pose[0].scale, glm::vec3(1));
    EXPECT_EQ(pose[1], library.nodes[1].rest);
    sample(clip, 3, pose);
    EXPECT_EQ(pose[0].scale, glm::vec3(2));
    sample(clip, 5, pose);
    EXPECT_EQ(pose[0].translation.x, 4);
}

TEST(CharacterAnimationClip, InterpolatedCubicQuaternionIsNormalized) {
    Clip clip{"turn", 1.f, {{0, Path::rotation, Interpolation::cubicSpline, {0.f,1.f},
        {{}, {0,0,0,1}, {}, {}, {0,0,1,0}, {}}}}};
    Transform pose[1];
    sample(clip, .5f, pose);
    EXPECT_NEAR(pose[0].rotation.z, .70710678f, 1.e-6f);
    EXPECT_NEAR(glm::length(pose[0].rotation), 1.f, 1.e-6f);
}

TEST(CharacterAnimationClip, SparseOverrideAndRepeatedImport) {
    auto input = document;
    auto values = data;
    auto scale = input.find(R"("byteOffset":112)");
    input.insert(scale, R"("sparse":{"count":1,
        "indices":{"bufferView":0,"componentType":5121,"byteOffset":232},
        "values":{"bufferView":0,"byteOffset":112}},)");
    values.back() = std::bit_cast<float>(std::uint32_t(1));
    Glb file;
    file.write(input, values);
    const auto library = loadLibrary(file.path);
    const auto& scales = library.clips.at(0).channels.at(2).values;
    EXPECT_EQ(scales[1], glm::vec4(1,1,1,0));
    const auto copy = loadLibrary(file.path);
    EXPECT_EQ(scales, copy.clips.at(0).channels.at(2).values);
    values.back() = std::bit_cast<float>(std::uint32_t(2));
    file.write(input, values);
    EXPECT_THROW(loadLibrary(file.path), std::runtime_error);
    EXPECT_EQ(scales[1], glm::vec4(1,1,1,0));
}

TEST(CharacterAnimationClip, RejectsMalformedAssets) {
    Glb file;
    EXPECT_THROW(loadLibrary(file.path), std::runtime_error);
    const auto corrupt = [&](std::string from, std::string to) {
        auto json = document;
        json.replace(json.find(from), from.size(), to);
        file.write(json);
        EXPECT_THROW(loadLibrary(file.path), std::runtime_error) << from;
    };
    corrupt("children\":[0]", "children\":[1]");
    corrupt("children\":[0]", "children\":[42]");
    corrupt("byteOffset\":80", "byteOffset\":228");
    corrupt("count\":6", "count\":4294967295");
    corrupt("CUBICSPLINE", "UNDEFINED");
    corrupt("translation\"}}", "rotation\"}}");
    corrupt("sampler\":0", "sampler\":3");
    corrupt("version\":\"2.0", "version\":\"1.0");
    corrupt("byteLength\":236", "uri\":\"missing.bin\",\"byteLength\":236");
    for (auto index : {0,1,5,20}) {
        auto values = data;
        values[index] = index == 1 ? 1.f : std::bit_cast<float>(std::uint32_t(0x7fc00000));
        file.write(document, values);
        EXPECT_THROW(loadLibrary(file.path), std::runtime_error);
    }
}
} // namespace
