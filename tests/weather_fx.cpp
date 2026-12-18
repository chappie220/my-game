#include "game/runtime/weather_fx.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <array>
#include <gtest/gtest.h>

namespace {
using namespace omg;
using namespace omg::settlement::walkable;
using enum env::WeatherKind;

env::WeatherSnapshot preset(env::WeatherKind kind) {
    env::Cell site{};
    site.up = {0., 0., 1.};
    site.wind = {1., 0., 0.};
    return env::weatherPreset(kind, site);
}

Frame scene(const WeatherFx &volume, env::WeatherKind kind, float seconds = .1f, float flash = 0.f) {
    const auto weather = preset(kind);
    Frame f;
    f.eyeWorld = {0.f, 0.f, 1.75f};
    f.viewProjection = glm::perspectiveRH_ZO(1.2f, 16.f / 9.f, .05f, 5000.f)
                     * glm::lookAtRH(f.eyeWorld, glm::vec3(1, 0, 2), glm::vec3(0, 0, 1));
    f.atmosphere.windPlanet = glm::vec4(weather.wind, 6371000.);
    f.atmosphere.fogLightning.z = flash;
    volume.append(f, weather, seconds);
    return f;
}

TEST(WeatherFx, AllRegimesAndRateScaling) {
    WeatherFx volume;
    volume.setShelters({}, {}, glm::mat4(1.f));
    for (auto kind : {clear, overcast, frost, gale, fog}) {
        EXPECT_EQ(weatherBatch(preset(kind)).count, 0u);
        EXPECT_TRUE(scene(volume, kind).draws.empty());
    }
    WeatherBatch previous{};
    for (auto kind : {lightRain, freezingRain, moderateRain, heavyRain, thunderstorm, rainstorm, extremeRainstorm}) {
        const auto batch = weatherBatch(preset(kind));
        EXPECT_EQ(batch.particle, Particle::Rain);
        EXPECT_GT(batch.count, previous.count);
        EXPECT_GT(batch.opacity, previous.opacity);
        EXPECT_GT(batch.exposure, previous.exposure);
        EXPECT_EQ(batch.lightning, kind == thunderstorm);
        previous = batch;
    }
    previous = {};
    for (auto kind : {lightSnow, moderateSnow, heavySnow, blizzard}) {
        const auto batch = weatherBatch(preset(kind));
        EXPECT_EQ(batch.particle, Particle::Snow);
        EXPECT_GT(batch.count, previous.count);
        previous = batch;
    }
    EXPECT_EQ(weatherBatch(preset(hail)).particle, Particle::Hail);
    EXPECT_EQ(weatherBatch(preset(sandstorm)).particle, Particle::Sand);
    EXPECT_FALSE(weatherBatch(preset(hail)).lightning);
    auto thaw = preset(rainstorm);
    thaw.hailRate = thaw.snowRate = .001;
    EXPECT_EQ(weatherBatch(thaw).particle, Particle::Rain);
    auto uncharged = preset(thunderstorm);
    uncharged.lightningRate = 0.;
    EXPECT_FALSE(weatherBatch(uncharged).lightning);
}

TEST(WeatherFx, StableInstancesAndSynchronousFlash) {
    WeatherFx volume;
    volume.setShelters({}, {}, glm::mat4(1.f));
    const auto first = scene(volume, thunderstorm);
    const auto again = scene(volume, thunderstorm);
    const auto next = scene(volume, thunderstorm, .13f);
    const auto peak = scene(volume, thunderstorm, .1f, 1.f);
    ASSERT_EQ(first.draws.size(), 1u);
    ASSERT_EQ(again.draws.size(), 1u);
    ASSERT_EQ(next.draws.size(), 1u);
    ASSERT_EQ(peak.draws.size(), 3u);
    for (const auto &d : peak.draws) {
        EXPECT_EQ(d.material.model, Material::Model::Weather);
        EXPECT_FALSE(d.castsShadow);
        ASSERT_TRUE(d.instances);
        EXPECT_FALSE(d.instances->empty());
        d.material.validate();
    }
    EXPECT_EQ(*first.draws.back().instances, *again.draws.back().instances);
    EXPECT_EQ(*first.draws.back().instances, *peak.draws.back().instances);
    EXPECT_NE(*first.draws.back().instances, *next.draws.back().instances);
    EXPECT_GT(peak.draws[1].instances->size(), 128u); // main channel plus forks
    EXPECT_GT(peak.draws[1].material.emissive.b, 10.f);
    EXPECT_EQ(scene(volume, rainstorm, .1f, 1.f).draws.size(), 1u);
}

TEST(WeatherFx, FirstStrikeProjectsIntoOpenWesternSky) {
    WeatherFx volume;
    volume.setShelters({}, {}, glm::mat4(1.f));
    const auto frame = scene(volume, thunderstorm, 0.f, 1.f);
    const auto vp = glm::perspectiveRH_ZO(1.255f, 16.f/9.f, .052f, 25000.f)
                  * glm::lookAtRH(frame.eyeWorld, frame.eyeWorld+glm::vec3(-1,0,.47f), glm::vec3(0,0,1));
    ASSERT_EQ(frame.draws.size(), 3u);
    unsigned visibleSegments = 0;
    for (const auto &m : *frame.draws[1].instances) {
        const auto p = vp*m[3];
        // Street view has a high facade on the right of the western sky.
        if (p.z>0 && p.z<p.w && p.x<-.12f*p.w && p.x>-.52f*p.w && std::abs(p.y)<.55f*p.w)
            ++visibleSegments;
    }
    EXPECT_GT(visibleSegments, 50u);
}

TEST(WeatherFx, EntirePrimitivesStayOutsideDistrictAndTransformedSurvey) {
    Plan plan;
    auto &parcel = plan.parcels.emplace_back();
    parcel.footprint = {-3., -3., 3., 3.};
    parcel.floors = 6;
    city::Snapshot survey{};
    auto &b = survey.buildings.emplace_back();
    b.footprint = {{90., 40.}, {97., 40.}, {97., 46.}, {90., 46.}};
    b.height = 20.;
    b.base = 102.;
    // Rotate the graded survey by +90 degrees, then translate it. The building
    // occupies [7,13] x [-2,5], with its roof at street elevation 22.
    const glm::mat4 transform{{0, 1, 0, 0}, {-1, 0, 0, 0}, {0, 0, 1, 0}, {53, -92, -100, 1}};
    WeatherFx volume;
    volume.setShelters(plan, survey, transform);
    for (auto kind : {extremeRainstorm, freezingRain, heavySnow, blizzard, hail, sandstorm}) {
        SCOPED_TRACE(env::weatherKindName(kind));
        for (float seconds : {0.f, 3.75f}) {
            const auto frame = scene(volume, kind, seconds);
            ASSERT_EQ(frame.draws.size(), 1u);
            const auto &d = frame.draws.front();
            ASSERT_TRUE(d.instances);
            EXPECT_GT(d.instances->size(), 100u);
            for (const auto &m : *d.instances) {
                glm::vec2 lo(m[3]), hi(m[3]);
                for (const auto &vertex : d.mesh->vertices) {
                    const glm::vec2 p(m * glm::vec4(vertex.position, 1));
                    lo = glm::min(lo, p);
                    hi = glm::max(hi, p);
                }
                ASSERT_TRUE(lo.x > 3 || hi.x < -3 || lo.y > 3 || hi.y < -3);
                ASSERT_TRUE(lo.x > 13 || hi.x < 7 || lo.y > 5 || hi.y < -2);
            }
        }
    }
    parcel.footprint = {-20., -20., 20., 20.};
    volume.setShelters(plan, survey, transform);
    EXPECT_TRUE(scene(volume, extremeRainstorm).draws.empty());
}

TEST(WeatherFx, StrikeDistanceAndPanTrackTheDischarge) {
    WeatherFx volume;
    volume.setShelters({}, {}, glm::mat4(1.f));
    Frame frame;
    frame.eyeWorld = {0, 0, 1};
    frame.atmosphere.fogLightning.z = 1.f;
    auto storm = preset(thunderstorm);
    auto flash = volume.append(frame, storm, 0.f);
    ASSERT_TRUE(flash);
    EXPECT_GT(flash->distance, 1400.f);
    EXPECT_LT(flash->distance, 1510.f);
    EXPECT_NEAR(flash->pan * flash->distance, -1320.f, .002f);
    frame.eyeWorld.x -= 100;
    auto secondPulse = volume.append(frame, storm, .17f);
    ASSERT_TRUE(secondPulse);
    EXPECT_EQ(secondPulse->id, flash->id);
    EXPECT_LT(secondPulse->distance, flash->distance);
    auto later = volume.append(frame, storm, 3600.f, {}, {.cycles=1.01});
    ASSERT_TRUE(later);
    EXPECT_EQ(later->id, 1u);
    frame.atmosphere.fogLightning.z = 0.f;
    EXPECT_FALSE(volume.append(frame, storm, 1.f));
}

TEST(WeatherFx, MovingCabinExcludesEntireStreaks) {
    WeatherFx volume;
    volume.setShelters({}, {}, glm::mat4(1.f));
    std::array<vehicles::Vehicle, 1> cars{};
    auto &v = cars.front();
    v.yaw = .8f;
    v.x = 4.f;
    v.y = -3.f;
    v.pitch = -.12f;
    const glm::vec2 forward(std::cos(v.yaw), std::sin(v.yaw));
    const auto toLocal = glm::transpose(glm::mat2(forward, glm::vec2(-forward.y, forward.x)));
    const auto box = vehicles::bounds(v);
    for (auto kind : {rainstorm, blizzard, hail}) {
        Frame f;
        f.eyeWorld = {v.x,v.y,1.2f};
        f.viewProjection = glm::perspectiveRH_ZO(1.2f, 16.f / 9.f, .05f, 5000.f)
                         * glm::lookAtRH(f.eyeWorld, f.eyeWorld+glm::vec3(forward,0), glm::vec3(0,0,1));
        const auto weather = preset(kind);
        f.atmosphere.windPlanet = glm::vec4(weather.wind,6371000.);
        volume.append(f, weather, .5f, cars);
        ASSERT_EQ(f.draws.size(), 1u);
        const auto &draw = f.draws.front();
        ASSERT_GT(draw.instances->size(), 100u);
        for (const auto &m : *draw.instances)
            for (const auto &vertex : draw.mesh->vertices) {
                const glm::vec3 p(m*glm::vec4(vertex.position,1));
                auto local = glm::abs(toLocal * (glm::vec2(p)-glm::vec2(box.x,box.y)));
                ASSERT_TRUE(local.x > box.hx || local.y > box.hy || p.z > box.z+box.hz);
            }
    }
}

TEST(WeatherFx, WheelSprayRequiresMotionAndSurfaceWaterOrSnow) {
    WeatherFx volume;
    auto plumes = [&](float speed, double wet, double snow) {
        std::array<vehicles::Vehicle,1> cars{};
        cars.front().speed = speed;
        auto weather = preset(clear);
        weather.wetness = wet;
        weather.snowCover = snow;
        Frame f;
        f.eyeWorld = {-6, 0, 2};
        volume.append(f, weather, .7f, cars);
        return f;
    };
    EXPECT_TRUE(plumes(10.f,0.,0.).draws.empty());
    EXPECT_TRUE(plumes(2.5f,1.,0.).draws.empty());
    const auto wet = plumes(12.f,1.,0.);
    const auto slow = plumes(5.f,1.,0.);
    const auto moist = plumes(12.f,.4,0.);
    const auto snow = plumes(12.f,0.,1.);
    for (const auto *frame : {&wet,&slow,&moist,&snow}) {
        ASSERT_EQ(frame->draws.size(), 2u);
        for (const auto &d : frame->draws) d.material.validate();
    }
    const auto &spray = *wet.draws.front().instances;
    EXPECT_GT(spray.size(), slow.draws.front().instances->size());
    EXPECT_GT(spray.size(), moist.draws.front().instances->size());
    EXPECT_GT(snow.draws.front().material.emissive.r, wet.draws.front().material.emissive.r);
    EXPECT_TRUE(std::ranges::any_of(spray, [](auto &m){return m[3].x < -2.f && m[3].z > .35f;}));
}
} // namespace
