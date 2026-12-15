#include "game/runtime/environment_view.hpp"
#include "game/settlement/xiangzhou_site.hpp"
#include "engine/settlement/global.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <gtest/gtest.h>

namespace {
using namespace omg;
using namespace settlement::walkable;

TEST(UnifiedAnchor, EmptySurveyHasNoLanding) {
    const city::Snapshot empty;
    EXPECT_FALSE(trySelectPlayableSite(empty,4));
    EXPECT_THROW(selectXiangzhouSite(empty,4),std::runtime_error);
}

TEST(UnifiedAnchor, SurveyRoadAtEarthRadius) {
    const auto plan=city::planSettlements({});
    const auto& world=plan.config.world;
    ASSERT_EQ(world.radius,6371000.);
    auto place=std::ranges::max_element(plan.places,{},&city::Place::residents);
    ASSERT_NE(place,plan.places.end());
    city::Request request{};
    request.config=plan.local(place->id);
    request.layers=city::Settlement|city::Districts|city::Streets;
    request.deferPavement=true;
    auto survey=city::generate(request);
    auto site=trySelectPlayableSite(survey,world.seed);
    ASSERT_TRUE(site) << place->id << " extent=" << survey.grid->extent();
    const auto anchor=makeAnchor(world,survey,*site);
    const auto tangent=planet::Tangent::at(survey.site.candidates.at(survey.site.chosen.value()).up*world.radius);
    for(auto p:{Point{},site->district.spawn,Point{132.001,-97.123,5.0987}}) {
        const auto expected=site->surveyPoint(p);
        const auto global=anchor.toPlanet(p);
        EXPECT_LT(glm::distance(global,tangent.planet({expected.x,expected.y,expected.z})),1e-6);
        const auto q=anchor.toLocal(global);
        EXPECT_LT(std::hypot(q.x-p.x,q.y-p.y,q.z-p.z),1e-6);
        const auto tile=anchor.planetTileModel(global);
        EXPECT_LT(glm::distance(glm::dvec3(tile[3]),glm::dvec3(p.x,p.y,p.z)),1e-4);
        EXPECT_LT(glm::distance(glm::dvec3(tile*glm::vec4(anchor.originPlanet()-global,1.)),glm::dvec3{}),1e-4);
    }
    for(double yaw:{-3.14,-1.2,0.,1.5708,3.14}) {
        const auto heading=anchor.planetHeading(yaw);
        EXPECT_NEAR(std::remainder(anchor.localYaw(heading)-yaw,2.*std::numbers::pi),0.,1e-12);
        EXPECT_LT(glm::distance(anchor.localToPlanetBasis()*glm::dvec3(std::cos(yaw),std::sin(yaw),0.),
                                tangent.axes*glm::dvec3(std::sin(heading),std::cos(heading),0.)),1e-12);
    }
    // Keep the same otherwise viable road geometry over a waterlogged grid.
    auto ocean=std::ranges::find_if(plan.regions,[&](const auto& region){
        return planet::sample(world,region.up).water==1.f;
    });
    ASSERT_NE(ocean,plan.regions.end());
    survey.site.candidates.at(survey.site.chosen.value()).up=ocean->up;
    survey.grid.emplace(request.config,survey.site);
    ASSERT_GT((*survey.grid)({0.,0.}).water,.1);
    EXPECT_FALSE(trySelectPlayableSite(survey,world.seed));
    survey.graph.edges.clear();
    EXPECT_FALSE(trySelectPlayableSite(survey,world.seed));
}
}

TEST(UnifiedAnchor, PlanetWeatherDrivesOccupiedRoom) {
    using namespace omg;
    const planet::Definition def;
    RuntimeConfig config;
    config.weatherHours=30;
    TaskSystem jobs(1);
    env::EnvironmentView weather(jobs,def,config);
    env::World reference(def);
    reference.advance(config.weatherHours);
    const auto up=glm::normalize(glm::dvec3(-.328,-.230,.916));
    const auto local=reference.local(up,424.);
    const auto outside=weather.outdoorAt(up,424.);
    EXPECT_DOUBLE_EQ(outside.kelvin,local.temperature);
    EXPECT_DOUBLE_EQ(outside.pressure,local.pressure);
    EXPECT_DOUBLE_EQ(outside.humidity,local.humidity);
    EXPECT_DOUBLE_EQ(outside.solar,local.irradiance);
    EXPECT_LT(weather.outdoorAt(up,1424.).pressure,outside.pressure);
    auto start=env::room(95.,{outside.kelvin+5.,outside.pressure,.25});
    start.occupants=1;
    start.conductance=25.;
    auto sealed=start,open=start;
    open.window=.22;
    env::indoorStep({&sealed,1},{},outside,900.);
    env::indoorStep({&open,1},{},outside,900.);
    EXPECT_LT(open.kelvin,sealed.kelvin);
    EXPECT_GT(sealed.co2Ppm(),open.co2Ppm());
    EXPECT_GT(open.co2Ppm(),start.co2Ppm()-10.);
    EXPECT_GT(std::abs(open.humidity()-sealed.humidity()),.01);
    env::EnvironmentView restored(jobs,def,config,30.125);
    EXPECT_DOUBLE_EQ(restored.hour(),30.125);
}
