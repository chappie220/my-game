#include "game/runtime/street_furniture.hpp"
#include "game/settlement/planet_roam.hpp"
#include "engine/settlement/global.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>

namespace {
using namespace omg;
using namespace settlement::walkable;

bool intersects(Rect a,Rect b) {
    return a.x0<b.x1 && a.x1>b.x0 && a.y0<b.y1 && a.y1>b.y0;
}

TEST(PlanetCityGen, DrainedSlabsReserveWalkwaysAndEntrances) {
    const auto atlas=city::planSettlements({});
    const auto place=std::ranges::max_element(atlas.places,{},&city::Place::residents);
    city::Request request{};
    request.config=atlas.local(place->id);
    request.deferPavement=true;
    auto survey=city::generate(request);
    const auto seed=atlas.config.world.seed;
    auto site=trySelectPlayableSite(survey,seed).value();
    PlanetRoam roam(site,survey);
    auto graded=*survey.grid;
    graded.grade([&](city::Point q,double z) {
        const auto p=roam.local(q,z);
        return site.surveyOrigin.z+roam.terrain(p.x,p.y,p.z);
    });
    auto graph=survey.graph;
    auto surface=roam.pavement(graph,std::cref(graded),PlanetRoam::WalkGrade::drained);
    const auto props=planetStreetProps(site.district,seed,roam,graph,surface);
    std::ranges::reverse(site.district.parcels);
    const auto replay=planetStreetProps(site.district,seed,roam,graph,surface);
    ASSERT_EQ(props.size(),replay.size());
    std::array<int,7> counts{};
    int slopes=0;
    for(std::size_t i=0;i<props.size();++i) {
        const auto &o=props[i];
        SCOPED_TRACE(testing::Message()<<i<<" at "<<o.center.x<<", "<<o.center.y);
        ++counts[unsigned(o.mesh)];
        EXPECT_EQ(o.mesh,replay[i].mesh);
        EXPECT_EQ(o.variation,replay[i].variation);
        EXPECT_EQ(o.center.x,replay[i].center.x);
        EXPECT_EQ(o.center.y,replay[i].center.y);
        EXPECT_EQ(o.center.z,replay[i].center.z);
        const auto f=streetFootprint(o);
        for(std::size_t j=0;j<i;++j) EXPECT_FALSE(intersects(f,streetFootprint(props[j])));
        EXPECT_FALSE(f.x1>stopWest && f.x0<stopEast);
        for(auto bay:parkingBays) if(bay.y*o.center.y>0.)
            EXPECT_FALSE(f.x0<bay.x+bayHalfLength && f.x1>bay.x-bayHalfLength);
        for(const auto &lot:site.district.parcels) {
            EXPECT_FALSE(intersects(f,lot.footprint));
            if(lot.origin.y*o.center.y<=0.) continue;
            if(lot.kind==Kind::MixedUse) for(double dx:{-10.70,0.,9.5}) {
                double x=lot.origin.x+dx*std::copysign(1.,lot.origin.y);
                EXPECT_FALSE(f.x0<x+1.6 && f.x1>x-1.6);
            }
        }
        const auto &n=o.seat.normal;
        slopes+=std::abs(n.y)>.01;
        for(double x:{f.x0,o.center.x,f.x1}) for(double y:{f.y0,o.center.y,f.y1}) {
            EXPECT_GE(std::abs(y),city::frontageLane+.18);
            EXPECT_GE(.5*city::frontageWidth-std::abs(y),1.8);
            EXPECT_FALSE(roam.drive(float(x),float(y)));
            const auto h=roam.walk(x,y).value();
            EXPECT_LT(o.center.z-o.half.z-o.seat.embed,h);
            EXPECT_NEAR(o.seat.height-(n.x*(x-o.center.x)+n.y*(y-o.center.y))/n.z,h,.0015);
        }
    }
    EXPECT_GT(slopes,0);
    for(auto n:counts) EXPECT_GT(n,0);
    const auto &east=site.surveyEast;
    const auto &origin=site.surveyOrigin;
    glm::mat4 local(glm::transpose(glm::dmat3{{east.x,east.y,0},{-east.y,east.x,0},{0,0,1}}));
    local[3]=glm::vec4(-glm::dmat3(local)*glm::dvec3(origin.x,origin.y,origin.z),1.);
    cutTreePits(surface.sidewalks,props,local);
    surface.sidewalks.finalize();
}
}
