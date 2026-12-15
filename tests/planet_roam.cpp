#include "game/settlement/planet_roam.hpp"
#include "game/settlement/walkable_walk.hpp"
#include "engine/settlement/global.hpp"
#include "engine/settlement/stream.hpp"
#include <gtest/gtest.h>

namespace {
using namespace omg;
using namespace settlement::walkable;

// Independent separating-axis check in survey metres, including rotated lots.
bool separated(const city::Polygon& a,const city::Polygon& b) {
    for(auto* polygon:{&a,&b}) {
        for(unsigned i=0;i<2;++i) {
            const auto edge=(*polygon)[i+1]-(*polygon)[i];
            const city::Point n{-edge.y,edge.x};
            auto project=[&](city::Point p){return glm::dot(p,n);};
            auto u=std::ranges::minmax(a,{},project),v=std::ranges::minmax(b,{},project);
            if(project(u.max)<=project(v.min)||project(v.max)<=project(u.min)) return true;
        }
    }
    return false;
}

TEST(PlanetRoam, SurveyedStreetToConnectedRoad) {
    const auto plan=city::planSettlements({});
    const auto place=std::ranges::max_element(plan.places,{},&city::Place::residents);
    ASSERT_NE(place,plan.places.end());
    city::Request request{};
    request.config=plan.local(place->id);
    request.deferPavement=true;
    auto survey=city::generate(request);
    const auto site=trySelectPlayableSite(survey,plan.config.world.seed).value();
    const PlanetRoam roam(site,survey);
    std::vector<city::Polygon> core;
    for(const auto& lot:site.district.parcels) {
        const auto r=lot.footprint;
        auto& polygon=core.emplace_back();
        for(const auto corner:{Point{r.x0,r.y0},Point{r.x1,r.y0},Point{r.x1,r.y1},Point{r.x0,r.y1}}) {
            auto q=site.surveyPoint(corner);
            polygon.emplace_back(q.x,q.y);
        }
    }
    unsigned replaced=0;
    for(const auto& b:survey.buildings) {
        const bool overlap=std::ranges::any_of(core,[&](const auto& p){return !separated(p,b.footprint);});
        EXPECT_EQ(roam.replaced(b.id),overlap) << b.id;
        replaced+=overlap;
        auto center=roam.local((b.footprint[0]+b.footprint[2])*.5,b.base);
        EXPECT_EQ(roam.blocked(center),!overlap) << b.id;
    }
    EXPECT_GT(replaced,0u);
    EXPECT_LT(replaced,survey.buildings.size());
    const auto far=roam.local({survey.grid->extent()+1.,0.},site.surveyOrigin.z);
    EXPECT_FALSE(roam.walk(far.x,far.y));

    vehicles::Vehicle car{vehicles::Model::electric,-31.f,-2.95f};
    const auto ground=[&](float x,float y){return roam.drive(x,y);};
    ASSERT_TRUE(vehicles::support(car,ground));
    const auto parked=vehicles::bounds({vehicles::Model::trail,12.f,3.02f,-.057f});
    const auto blocked=[&](const vehicles::Obb& b){return roam.occupied(b)||vehicles::overlaps(b,parked);};
    for(int i=0;i<1800&&car.x<115.f;++i) {
        ASSERT_TRUE(vehicles::tick(car,roam.cruise(car),1.f/60,ground,blocked)) << i<<" "<<car.x<<","<<car.y;
    }
    ASSERT_GE(car.x,115.f);
    ASSERT_GT(car.x,site.district.roads.back().b.x);
    const auto q=site.surveyPoint({car.x,car.y,car.z});
    auto closest=[&](const city::Edge& e) {
        double d=std::numeric_limits<double>::infinity();
        for(std::size_t i=1;i<e.line.size();++i) {
            auto a=e.line[i-1],v=e.line[i]-a,w=city::Point(q.x,q.y)-a;
            d=std::min(d,glm::length(w-v*std::clamp(glm::dot(w,v)/glm::dot(v,v),0.,1.)));
        }
        return d;
    };
    auto edge=std::ranges::min_element(survey.graph.edges,{},closest);
    EXPECT_NE(edge->id,site.surveyRoad);
    EXPECT_NE(edge->road,city::Road::Path);
    EXPECT_LT(closest(*edge),.5);
    EXPECT_NEAR(q.z,(*survey.grid)({q.x,q.y}).height+.14,.03);
    auto off=car;
    off.y+=float(edge->width);
    EXPECT_TRUE(roam.occupied(vehicles::bounds(off)));

    Walker walker(site.district,[](city::Id){return Controllers{};});
    walker.outdoorGeometry([&](double x,double y){return roam.walk(x,y);},[&](Point p){return roam.blocked(p);});
    ASSERT_TRUE(walker.moveTo({-24.,0.}));
    ASSERT_TRUE(walker.moveTo({90.,0.}));
    ASSERT_TRUE(walker.moveTo({car.x,car.y}));
    EXPECT_NEAR(walker.feet().z,car.z,.03);
    ASSERT_TRUE(walker.moveTo({off.x,off.y}));
    EXPECT_FALSE(roam.drive(off.x,off.y));

    // A single isolated frontage has no onward connection, even on dry land.
    const auto street=*std::ranges::find(survey.graph.edges,site.surveyRoad,&city::Edge::id);
    survey.graph.edges={street};
    EXPECT_FALSE(trySelectPlayableSite(survey,plan.config.world.seed));
}

TEST(PlanetRoam, InvalidVehicleInputsAreNotCollisions) {
    vehicles::Vehicle car;
    auto ground=[](float,float){return std::optional{0.f};};
    auto occupied=[](const vehicles::Obb&){return false;};
    EXPECT_THROW(vehicles::tick(car,{},NAN,ground,occupied),std::invalid_argument);
    EXPECT_THROW(vehicles::tick(car,(vehicles::Input{NAN,0}),.02f,ground,occupied),std::invalid_argument);
    EXPECT_THROW(vehicles::support(car,[](float,float){return std::optional{NAN};}),std::logic_error);
}
}
