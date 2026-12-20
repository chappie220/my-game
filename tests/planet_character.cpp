#include "game/runtime/planet_surface.hpp"
#include "game/runtime/planet_water.hpp"
#include "engine/persistence/world_save.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/terrain/collision.hpp"

#include <algorithm>
#include <chrono>
#include <gtest/gtest.h>
#include <thread>

namespace {
using namespace omg::planet;
namespace p = omg::physics;
using D = glm::dvec3;
constexpr D meadow{-.2035210376, .3498218489, .9144418305};
constexpr D slope{-.782288991768762, -.163092245193329, .601186204861034};
constexpr auto advanced = p::CharacterStepStatus::advanced;

struct Zone {
    Definition def;
    omg::TaskSystem workers{3};
    omg::ResourceManager resources{workers};
    TileStream stream{resources, def, 16, 32, 128, playableTerrain, "bed/"};
    D up, front;
    std::vector<Request> requests;

    Zone(D point, double heading) : up(unitDirection(point)) {
        const auto axes = Tangent::at(up).axes;
        front = axes[1] * std::cos(heading) + axes[0] * std::sin(heading);
        const auto t = locate(up, 19);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                requests.push_back({{{t.face, t.level, t.x + x, t.y + y}, 0}, 1, 0});
        load(requests);
    }
    void load(std::span<const Request> next) {
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        do {
            stream.update(next);
            stream.submitted();
            std::this_thread::yield();
        } while (!stream.settled() && std::chrono::steady_clock::now() < limit);
        ASSERT_TRUE(stream.settled());
    }
    Hit floor() const {
        for (auto &tile : stream.active())
            if (auto h = ground(def, *tile, up))
                return *h;
        throw std::logic_error("no active floor");
    }
};

TEST(PlanetCharacter, ForestLandingReservesBothCasesAlongsideCity) {
    Zone zone({-.0984172890131, -.0895741945090, .9911056961300}, 0);
    omg::RuntimeConfig config;
    config.characterAsset = OMG_TEST_CHARACTER_GLB;
    PlanetSurface play(zone.def, zone.stream, zone.floor(), zone.front, config, {}, true, 0, false);
    omg::FrameClock clock;
    play.update(zone.stream, {}, clock.advance(1./60));
    const glm::dvec4 city(meadow, 42.);
    std::vector<glm::dvec4> areas{city};
    play.reserveCargo(areas);
    ASSERT_EQ(areas.size(), 3u);
    EXPECT_EQ(areas.front(), city);
    const auto left = glm::cross(zone.up, zone.front);
    for (unsigned i = 0; i < 2; ++i) {
        const auto centre = unitDirection(zone.floor().position +
            (i == 0 ? 2.15 * zone.front : 3.35 * zone.front + 1.7 * left));
        const auto &area = areas[i+1];
        EXPECT_LE(glm::distance(centre, D(area)) * zone.def.radius + glm::length(D(crateHalf[i])), area.w);
        EXPECT_LT(area.w, 2.);
    }
}

TEST(PlanetCharacter, InputBetweenTicksAndContinuousFlightHandoff) {
    Zone zone(meadow, 0);
    omg::RuntimeConfig config;
    config.characterAsset = OMG_TEST_CHARACTER_GLB;
    PlanetSurface play(zone.def, zone.stream, zone.floor(), zone.front, config, {}, true, 0, true);
    omg::InputState keys;
    keys.setFocus(true);
    omg::FrameClock clock;
    const auto render = [&] {
        play.update(zone.stream, keys, clock.advance(1./240));
        keys.beginFrame();
    };
    const auto press = [&](omg::Key key, bool down = true) { keys.apply(omg::ButtonEvent{key, down}); };
    render();
    EXPECT_EQ(play.camera().arm, 0);
    const auto original = play.pose();
    keys.apply(omg::MotionEvent{0, 0, 100, 0, false});
    press(omg::Key::leftCtrl);
    render();
    EXPECT_EQ(play.pose().forward, original.forward);
    EXPECT_NEAR(glm::dot(play.camera().forward, zone.front), std::cos(.3), 1.e-6);
    render();
    render();
    EXPECT_NEAR(glm::dot(play.camera().forward, zone.front), std::cos(.3), 1.e-6);
    EXPECT_EQ(play.pose().stance, p::Stance::crouching);
    press(omg::Key::leftCtrl, false);
    press(omg::Key::v);
    render();
    EXPECT_FALSE(play.thirdPerson());
    press(omg::Key::v, false);
    render();
    press(omg::Key::v);
    render();
    EXPECT_TRUE(play.thirdPerson());
    keys.apply(omg::WheelEvent{0, -.01f});
    for (int i=0; i<140; ++i) render();
    EXPECT_EQ(play.pose().stance, p::Stance::standing);
    ASSERT_GT(play.camera().arm, 4.);
    ASSERT_FALSE(play.takeoff());
    press(omg::Key::o);
    for (int i=0; i<130 && !play.takeoff(); ++i) {
        const auto last = play.camera().arm;
        render();
        EXPECT_LT(play.camera().arm, last);
    }
    ASSERT_EQ(play.takeoff(), 65.);
    EXPECT_LT(play.camera().arm, .025);
}

TEST(PlanetCharacter, WheelPaceSurvivesShiftAndFocusLossAndOnlyOTakesOff) {
    Zone zone(meadow, 0);
    omg::RuntimeConfig config;
    config.characterAsset = OMG_TEST_CHARACTER_GLB;
    PlanetSurface play(zone.def, zone.stream, zone.floor(), zone.front, config, {}, true, 0, false);
    omg::InputState keys;
    omg::FrameClock clock;
    const auto render = [&](double dt = 1./60) {
        play.update(zone.stream, keys, clock.advance(dt));
        keys.beginFrame();
        omg::Frame frame;
        play.draw(frame, 1120, 720);
        return frame.overlay;
    };
    render();
    EXPECT_EQ(play.takeWork().hudBuilds, 1u);
    keys.apply(omg::WheelEvent{0, -50.f});
    const auto slow = render(1./240); // no fixed tick
    ASSERT_TRUE(slow);
    ASSERT_FALSE(slow->patches.empty());
    EXPECT_FLOAT_EQ(play.paceSpeed(), .65f);
    EXPECT_EQ(play.takeWork().hudBuilds, 1u);
    for (int i=0; i<42; ++i)
        EXPECT_EQ(render(), slow);
    EXPECT_EQ(play.takeWork().hudBuilds, 0u);
    EXPECT_FALSE(play.takeoff());
    keys.apply(omg::WheelEvent{0, .001f});
    EXPECT_EQ(render(), slow); // unchanged rounded readout
    EXPECT_GT(play.paceSpeed(), .65f);
    EXPECT_EQ(play.takeWork().hudBuilds, 0u);
    keys.apply(omg::WheelEvent{0, 50.f});
    EXPECT_NE(render(), slow);
    EXPECT_FLOAT_EQ(play.paceSpeed(), 4.8f);
    keys.apply(omg::WheelEvent{0, -7.5f});
    keys.apply(omg::WheelEvent{0, .25f});
    keys.apply(omg::ButtonEvent{omg::Key::s, true});
    render(1./15); // four fixed ticks, one adjustment
    constexpr float selected = 4.8f - 7.25f * .25f;
    EXPECT_FLOAT_EQ(play.paceSpeed(), selected);
    for (int i=0; i<20; ++i) render();
    EXPECT_NEAR(play.speed(), selected, .02);
    keys.apply(omg::ButtonEvent{omg::Key::leftShift, true});
    render();
    EXPECT_GT(play.speed(), selected);
    EXPECT_LT(play.speed(), 6.);
    for (int i=0; i<20; ++i) render();
    EXPECT_NEAR(play.speed(), 6., .02);
    EXPECT_FLOAT_EQ(play.paceSpeed(), selected);
    keys.apply(omg::ButtonEvent{omg::Key::leftShift, false});
    for (int i=0; i<15; ++i) render();
    EXPECT_NEAR(play.speed(), selected, .02);
    keys.setFocus(false);
    keys.apply(omg::WheelEvent{0, -50.f});
    keys.apply(omg::ButtonEvent{omg::Key::o, true});
    for (int i=0; i<42; ++i) render();
    EXPECT_NEAR(play.speed(), 0., .01);
    EXPECT_FLOAT_EQ(play.paceSpeed(), selected);
    EXPECT_FALSE(play.takeoff());
    keys.setFocus(true);
    keys.apply(omg::ButtonEvent{omg::Key::o, true});
    for (int i=0; i<42 && !play.takeoff(); ++i) render();
    EXPECT_EQ(play.takeoff(), 65.);
}

TEST(CharacterSkinning, PlanetRetainsBindMeshesWhileMovingAndSwitchingPerspective) {
    Zone zone(meadow, 0);
    omg::RuntimeConfig config;
    config.characterAsset = OMG_TEST_CHARACTER_GLB;
    PlanetSurface play(zone.def, zone.stream, zone.floor(), zone.front, config, {}, true, 0, false);
    omg::InputState keys;
    keys.setFocus(true);
    omg::FrameClock clock;
    omg::Frame frame;
    const auto render = [&] {
        play.update(zone.stream, keys, clock.advance(1./60));
        keys.beginFrame();
        frame.draws.clear();
        frame.residentMeshes.clear();
        frame.joints.clear();
        play.draw(frame, 1120, 720);
    };
    render();
    EXPECT_FLOAT_EQ(play.paceSpeed(), 1.35f);
    const auto pinned = frame.residentMeshes;
    ASSERT_FALSE(pinned.empty());
    EXPECT_EQ(play.takeWork().meshBuilds, pinned.size());
    const auto rest = frame.joints;
    ASSERT_EQ(rest.size(), 45u);
    keys.apply(omg::ButtonEvent{omg::Key::s, true});
    for (int i = 0; i < 30; ++i) {
        render();
        EXPECT_EQ(frame.residentMeshes, pinned);
        EXPECT_EQ(frame.joints.size(), rest.size());
        unsigned cores = 0, fringes = 0;
        for (const auto &draw : frame.draws) {
            if (draw.mesh->skin.empty()) continue;
            EXPECT_NE(std::ranges::find(pinned, draw.mesh), pinned.end());
            if (draw.strandFringe) ++fringes;
            else ++cores;
            EXPECT_EQ(draw.jointOffset, 0u);
            EXPECT_EQ(draw.jointCount, 45u);
            EXPECT_EQ(draw.castsShadow, !draw.strandFringe);
        }
        EXPECT_EQ(cores, pinned.size());
        EXPECT_GT(fringes, 0u);
    }
    EXPECT_GT(play.walked(), .5);
    EXPECT_NE(frame.joints, rest);
    keys.apply(omg::ButtonEvent{omg::Key::s, false});
    keys.apply(omg::ButtonEvent{omg::Key::v, true});
    for (int i = 0; i < 32; ++i) render();
    EXPECT_TRUE(frame.joints.empty());
    EXPECT_EQ(frame.residentMeshes, pinned);
    keys.apply(omg::ButtonEvent{omg::Key::v, false});
    render();
    keys.apply(omg::ButtonEvent{omg::Key::v, true});
    for (int i = 0; i < 12; ++i) render();
    EXPECT_EQ(frame.residentMeshes, pinned);
    EXPECT_EQ(frame.joints.size(), rest.size());
    EXPECT_EQ(play.takeWork().meshBuilds, 0u);
}

TEST(PlanetCharacter, OceanTakeoffUsesFreeSurfaceInsteadOfSeabed) {
    const D shore = unitDirection({.781598263005491, -.083908587027065, -.618112857243660});
    const auto axes = Tangent::at(shore).axes;
    Zone zone(shore * 6371000. + 18. * (axes[0]*std::sin(.9) + axes[1]*std::cos(.9)), .9);
    const auto bed = zone.floor();
    ASSERT_LT(glm::length(bed.position), zone.def.radius - 2.);
    omg::RuntimeConfig config;
    config.characterAsset = OMG_TEST_CHARACTER_GLB;
    PlanetSurface play(zone.def, zone.stream, bed, zone.front, config, {}, false, 0, true);
    omg::InputState keys;
    keys.setFocus(true);
    omg::FrameClock clock;
    const auto frame = [&] {
        play.update(zone.stream, keys, clock.advance(1./120));
        keys.beginFrame();
        return glm::length(play.camera().eye) - zone.def.radius;
    };
    EXPECT_NEAR(frame(), 1.75, .01);
    double eye{};
    for (int i=0; i<120; ++i)
        eye = frame();
    EXPECT_LT(eye, .5);
    keys.apply(omg::ButtonEvent{omg::Key::o, true});
    for (int i=0; i<90 && !play.takeoff(); ++i) {
        const double next = frame();
        EXPECT_LT(std::abs(next - eye), .18);
        eye = next;
    }
    ASSERT_EQ(play.takeoff(), 65.);
    EXPECT_NEAR(eye, 1.75, .012);
    EXPECT_NEAR(glm::length(flightDatum(zone.def, bed.position)) - zone.def.radius, 0., 1.e-6);
}

TEST(PlanetCharacter, DeferredPushOnStitchedGroundAndFrozenInput) {
    Zone zone(meadow, 0);
    PlanetPhysics play(zone.def, zone.stream, zone.floor(), zone.front);
    ASSERT_EQ(play.world().snapshot().bodies.size(), 2u);
    for (int i = 0; i < 120; ++i)
        ASSERT_EQ(play.step({}), advanced);
    const auto start = play.world().snapshot().bodies.front().current.center;
    for (int i = 0; i < 86; ++i)
        ASSERT_EQ(play.step({1}), advanced) << i;
    const auto end = play.world().snapshot().bodies.front().current.center;
    EXPECT_GT(play.pushes(), 0u);
    EXPECT_GT(glm::dot(end - start, zone.front), .3);
    const auto prior = play.committed();
    zone.load({});
    play.sync(zone.stream);
    SurfaceInput input;
    input.yaw = {1, .23};
    for (int i = 0; i < 600; ++i) {
        ASSERT_EQ(play.step(input), p::CharacterStepStatus::waitingForCoverage);
        ASSERT_EQ(play.committed().sample(.25).foot, prior.current.foot);
        ASSERT_EQ(play.committed().velocity, prior.velocity);
        ASSERT_EQ(play.committed().consumed, prior.consumed);
    }
    zone.load(zone.requests);
    play.sync(zone.stream);
    ASSERT_EQ(play.step(input), advanced);
    EXPECT_EQ(play.committed().consumed, input.yaw);
    EXPECT_EQ(play.committed().tick, prior.tick + 1);
}

TEST(PlanetCharacter, MantleRealSettledCrateAndJumpFromIt) {
    Zone zone(meadow, 0);
    PlanetPhysics play(zone.def, zone.stream, zone.floor(), zone.front);
    for (int n=0; n<118; ++n)
        ASSERT_EQ(play.step({float(n>=90 && n<108)}), advanced);
    ASSERT_EQ(play.step({.climb=true}), advanced);
    ASSERT_EQ(play.committed().state, p::LocomotionState::Mantle) << testing::PrintToString(play.rejection());
    for (int i=0; i<60 && play.committed().state==p::LocomotionState::Mantle; ++i) {
        ASSERT_EQ(play.step({}), advanced);
        ASSERT_FALSE(play.rejection()) << testing::PrintToString(play.rejection());
    }
    ASSERT_EQ(play.committed().state, p::LocomotionState::Grounded);
    ASSERT_TRUE(play.committed().deck);
    ASSERT_EQ(play.step({.jump=true}), advanced);
    EXPECT_EQ(play.committed().action, p::Action::jumped);
}

TEST(PlanetCharacter, UnrestrainedLoadSlidesOnActualHillside) {
    Zone zone(slope, 3.05246);
    PlanetPhysics play(zone.def, zone.stream, zone.floor(), zone.front);
    ASSERT_FALSE(play.world().snapshot().bodies.empty());
    const auto start = play.world().snapshot().bodies.front().current.center;
    for (int i = 0; i < 100; ++i)
        ASSERT_EQ(play.step({}), advanced);
    const auto end = play.world().snapshot().bodies.front().current.center;
    EXPECT_GT(glm::dot(end - start, zone.front), .2);
    EXPECT_LT(glm::length(end), glm::length(start));
}

TEST(PlanetCharacter, SurfacePoseAndAppearanceRoundTripThroughWorldSave) {
    Zone zone(meadow, .15);
    PlanetPhysics play(zone.def, zone.stream, zone.floor(), zone.front);
    for (int i = 0; i < 20; ++i)
        ASSERT_EQ(play.step({1}), advanced);
    const auto &pose = play.current();
    WorldSave slot;
    slot.expedition.up = unitDirection(pose.foot);
    const auto axes = Tangent::at(slot.expedition.up).axes;
    slot.expedition.heading = std::atan2(glm::dot(D(pose.forward), axes[0]), glm::dot(D(pose.forward), axes[1]));
    slot.expedition.altitude = 1.75;
    slot.hour = 13;
    slot.pitch = .2;
    slot.profile = omg::character::randomize(zone.def.seed);
    slot.thirdPerson = true;
    const auto path = std::filesystem::temp_directory_path() /
        ("omg-ground-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    saveWorld(path, zone.def, slot);
    const auto restored = loadWorld(path, zone.def);
    std::filesystem::remove(path);
    ASSERT_TRUE(restored);
    EXPECT_EQ(restored->expedition.up, slot.expedition.up);
    EXPECT_EQ(restored->expedition.heading, slot.expedition.heading);
    EXPECT_EQ(restored->profile, slot.profile);
    EXPECT_EQ(restored->thirdPerson, slot.thirdPerson);
    EXPECT_FALSE(restored->grounded);
}
} // namespace
