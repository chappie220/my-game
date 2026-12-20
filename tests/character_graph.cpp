#include "game/character/model.hpp"
#include <fstream>
#include <gtest/gtest.h>
#include <limits>
#include <random>

namespace {
using namespace omg::animation;
const auto directory = std::filesystem::path(OMG_TEST_CHARACTER_GLB).parent_path() / "animations";

TEST(CharacterAnimationClip, LibraryActionsSyncAndCrossfade) {
    const auto loaded = loadLibrary(directory / "locomotion.glb");
    ASSERT_EQ(loaded.clips.size(), 15u);
    ASSERT_EQ(loaded.nodes.size(), jointCapacity);
    auto target = loaded;
    target.clips.clear();
    MotionBank bank(directory, target);
    ASSERT_EQ(bank.workspace(), 0u);
    MotionGraph graph(bank);
    EXPECT_NEAR(graph.point(State::ground, 0).frequency, 1.f / 3.4f, .0001f);
    EXPECT_THROW(bank.pose(Action::idle, std::numeric_limits<float>::quiet_NaN(), {}), std::invalid_argument);
    const auto pair = graph.point(State::ground, 2.325f);
    EXPECT_EQ(pair.a, Action::walk);
    EXPECT_EQ(pair.b, Action::jog);
    EXPECT_NEAR(pair.weight, .5f, 1.e-5f);
    const auto mixed = graph.update(State::ground, 2.325f, .24f);
    auto reference = bank.pose(Action::walk, graph.phase(), {});
    blend(reference, bank.pose(Action::jog, graph.phase(), {}), pair.weight);
    EXPECT_EQ(mixed, reference);
    const auto phase = graph.phase();
    graph.update(State::ground, 3.31f, .005f);
    EXPECT_NEAR(graph.phase() - phase, .005f * 3.31f / 2.31f, .0001f);
    const auto before = graph.update(State::ground, 3.31f, .001f);
    const auto first = graph.update(State::jump, 3.31f, .001f);
    for (unsigned i = 0; i < first.size(); ++i)
        EXPECT_GT(std::abs(glm::dot(before[i].rotation, first[i].rotation)), .99999f);
    const auto end = graph.update(State::jump, 3.31f, .2f);
    EXPECT_EQ(end, bank.pose(Action::jump, graph.phase(), {}));
    for (auto mode :
         {State::fall, State::vault, State::mantle, State::dive, State::swim, State::slide, State::crouch}) {
        auto x = graph.update(mode, 1.1f, .04f);
        auto y = graph.update(State::ground, 1.1f, .001f);
        EXPECT_GT(std::abs(glm::dot(x[3].rotation, y[3].rotation)), .99999f);
    }
    EXPECT_THROW(MotionGraph(bank, GraphConfig{.fadeSeconds = 0}), std::invalid_argument);
    EXPECT_THROW(graph.update(State::ground, std::numeric_limits<float>::quiet_NaN(), .1f),
                 std::invalid_argument);
    EXPECT_THROW(MotionBank(directory / "absent", target), std::runtime_error);
}
TEST(CharacterAnimationClip, ReloadKeepsPhaseAndRejectsInvalidRigOrChannels) {
    auto source = loadLibrary(directory / "locomotion.glb");
    const auto standalone = directory / "absent";
    auto &clip = source.clips.at(1);
    ASSERT_EQ(clip.name, "walk");
    EXPECT_THROW(sample(clip, 0, {}), std::invalid_argument);
    for (auto &key : clip.channels.at(0).values)
        key.z += 2;
    MotionBank bank(standalone, source);
    EXPECT_FLOAT_EQ(bank.pose(Action::walk, .25f, {})[0].translation.z, 0);
    MotionGraph graph(bank);
    auto prior = graph.update(State::ground, 1.35f, .3f);
    auto &rotation = clip.channels.at(1);
    for (auto &key : rotation.values)
        key = {0, 1, 0, 0};
    MotionBank changed(standalone, source);
    graph.replace(changed);
    auto first = graph.update(State::ground, 1.35f, .001f);
    EXPECT_NEAR(graph.phase(), .301f, 1.e-5f);
    EXPECT_GT(std::abs(glm::dot(prior[0].rotation, first[0].rotation)), .99999f);
    auto last = graph.update(State::ground, 1.35f, .2f);
    EXPECT_NEAR(std::abs(last[0].rotation.y), 1.f, 1.e-5f);
    source.nodes[3].rest.scale.x = 0;
    EXPECT_THROW(MotionBank(standalone, source), std::runtime_error);
    source.nodes[3].rest.scale.x = 1;
    clip.channels.resize(1);
    EXPECT_THROW(MotionBank(standalone, source), std::runtime_error);
}
TEST(CharacterAnimationClip, MixamoHumanoidNamesAndBindSpace) {
    EXPECT_EQ(jointIndex("mixamorig:Hips"), 0u);
    EXPECT_EQ(jointIndex("mixamorig:LeftArm"), 3u);
    EXPECT_EQ(jointIndex("mixamorig:LeftHandIndex1"), 17u);
    EXPECT_EQ(jointIndex("RightLowerLeg"), 11u);
    EXPECT_EQ(jointIndex("LeftUpperArm"), 3u);
    EXPECT_EQ(jointIndex("l-ankle"), 7u);
    EXPECT_FALSE(jointIndex("mixamorig:LeftShoulder"));
}

// Standard animation-only GLB. Centimetre units, Z-rotated parent,
// different proportions, and a single anonymous take resolved by filename.
TEST(CharacterAnimationClip, ForeignTakeUsesBindAxesLegRatioAndInPlaceRoot) {
    struct Temp {
        std::filesystem::path dir =
            std::filesystem::temp_directory_path() / ("omg-motion-" + std::to_string(std::random_device{}()));
        ~Temp() {
            std::error_code ec;
            std::filesystem::remove(dir / "walk.glb", ec);
            std::filesystem::remove(dir, ec);
        }
    } t;
    ASSERT_TRUE(std::filesystem::create_directory(t.dir));
    std::string json = R"({
      "asset":{"version":"2.0"},
      "nodes":[
       {"name":"Armature","rotation":[0,0,0.70710678,0.70710678],"children":[1]},
       {"name":"mixamorig:Hips","translation":[0,100,0],"children":[2,4,6,9,11]},
       {"name":"mixamorig:Neck","translation":[0,60,0],"children":[3]},
       {"name":"mixamorig:Head","translation":[0,10,0]},
       {"name":"mixamorig:LeftArm","translation":[20,40,0],"children":[5]},
       {"name":"mixamorig:LeftForeArm","translation":[30,0,0]},
       {"name":"mixamorig:LeftUpLeg","translation":[12,0,0],"children":[7]},
       {"name":"mixamorig:LeftLeg","translation":[0,-50,0],"children":[8]},
       {"name":"mixamorig:LeftFoot","translation":[0,-50,0]},
       {"name":"mixamorig:RightArm","translation":[-20,40,0],"children":[10]},
       {"name":"mixamorig:RightForeArm","translation":[-30,0,0]},
       {"name":"mixamorig:RightUpLeg","translation":[-12,0,0],"children":[12]},
       {"name":"mixamorig:RightLeg","translation":[0,-50,0],"children":[13]},
       {"name":"mixamorig:RightFoot","translation":[0,-50,0]}],
      "buffers":[{"byteLength":64}],
      "bufferViews":[{"buffer":0,"byteLength":64}],
      "accessors":[
        {"bufferView":0,"type":"SCALAR","componentType":5126,"count":2,"min":[0],"max":[1]},
        {"bufferView":0,"type":"VEC3","componentType":5126,"count":2,"byteOffset":8},
        {"bufferView":0,"type":"VEC4","componentType":5126,"count":2,"byteOffset":32}],
      "animations":[{"samplers":[{"input":0,"output":1},{"input":0,"output":2}],
        "channels":[{"sampler":0,"target":{"node":1,"path":"translation"}},
                    {"sampler":1,"target":{"node":4,"path":"rotation"}}]}]
    })";
    auto write = [&] {
        while (json.size() % 4)
            json += ' ';
        const float bin[] = {0, 1, 0, 100, 0, 100, 110, 0, 0, 0, 0, 1, 0, 0, -.70710678f, .70710678f};
        const std::uint32_t header[] = {0x46546c67, 2, unsigned(28 + json.size() + sizeof(bin)),
                                        unsigned(json.size()), 0x4e4f534a};
        const std::uint32_t chunk[] = {sizeof(bin), 0x004e4942};
        std::ofstream out(t.dir / "walk.glb", std::ios::binary);
        out.write(reinterpret_cast<const char *>(header), sizeof(header)) << json;
        out.write(reinterpret_cast<const char *>(chunk), sizeof(chunk));
        out.write(reinterpret_cast<const char *>(bin), sizeof(bin));
    };
    write();
    auto target = loadLibrary(directory / "locomotion.glb");
    MotionBank bank(t.dir, target);
    std::vector<Transform> scratch(bank.workspace());
    ASSERT_EQ(scratch.size(), 14u);
    EXPECT_THROW(bank.pose(Action::walk, 1, {}), std::invalid_argument);
    const auto pose = bank.pose(Action::walk, 1, scratch);
    const auto length = [&](int i) { return glm::length(target.nodes[i].rest.translation); };
    EXPECT_NEAR(pose[0].translation.y, .1f * (length(6) + length(7)), .0001f);
    EXPECT_FLOAT_EQ(pose[0].translation.x, 0);
    EXPECT_FLOAT_EQ(pose[0].translation.z, 0);
    auto arm = pose[0].rotation * pose[3].rotation * glm::normalize(target.nodes[4].rest.translation);
    EXPECT_LT(arm.y, -.999f);
    json.replace(json.find("LeftArm"), 7, "NoArm");
    write();
    EXPECT_THROW(MotionBank(t.dir, target), std::runtime_error);
}
} // namespace
