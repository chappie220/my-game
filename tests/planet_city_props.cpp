#include "game/runtime/street_furniture.hpp"
#include "game/runtime/avenue_tree.hpp"
#include "game/settlement/planet_roam.hpp"
#include "engine/settlement/global.hpp"
#include "engine/settlement/stream.hpp"
#include "game/settlement/walkable_facade.hpp"
#include <iostream>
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

TEST(PlanetCityGen, AllRootFlaresClearTheNarrowGrateAtEveryYaw) {
    for(unsigned variant=0;variant<5;++variant) {
        auto tree=avenueTree(variant);
        EXPECT_LT(tree->bounds.minimum.y,0.f);
        unsigned roots=0;
        for(const auto &v:tree->vertices) {
            const double radial=2.34*std::hypot(v.position.x,v.position.z);
            EXPECT_LE(radial,2.34001);
            if(v.position.y<=.41401f) {
                ++roots;
                EXPECT_LT(radial,.24*pocketHalfWidth/pitHalfWidth);
            }
        }
        EXPECT_GT(roots,0u);
    }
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
    double minWalk=100., minEmbed=100., maxError=0.;
    std::vector<Rect> entrances;
    for(const auto &lot:site.district.parcels) {
        const double side=std::copysign(1.,lot.origin.y);
        for(const auto &v:exterior(lot,place->id)) {
            if((v.finish!=Finish::Door && v.finish!=Finish::Storefront) ||
               std::abs(v.center.z-v.half.z)>.001) continue;
            const double x=lot.origin.x+side*v.center.x;
            entrances.push_back({x-1.6, std::min(0.,lot.origin.y),x+1.6,std::max(0.,lot.origin.y)});
        }
    }
    EXPECT_EQ(entrances.size(),11u);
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
            if(o.mesh==PropMesh::Tree) {
                auto form=treeForm(o.variation);
                const double r=std::max(form.radiusX,form.radiusY)+.68;
                EXPECT_FALSE(intersects({o.center.x-r,o.center.y-r,o.center.x+r,o.center.y+r},lot.footprint));
            }
        }
        for(auto door:entrances) EXPECT_FALSE(intersects(f,door));
        const auto &n=o.seat.normal;
        slopes+=std::abs(n.y)>.01;
        for(double x:{f.x0,o.center.x,f.x1}) for(double y:{f.y0,o.center.y,f.y1}) {
            EXPECT_GE(std::abs(y),city::frontageLane+.18);
            EXPECT_GE(.5*city::frontageWidth-std::abs(y),1.8);
            EXPECT_FALSE(roam.drive(float(x),float(y)));
            const auto h=roam.walk(x,y).value();
            EXPECT_LT(o.center.z-o.half.z-o.seat.embed,h);
            const double projected=o.seat.height-(n.x*(x-o.center.x)+n.y*(y-o.center.y))/n.z;
            EXPECT_NEAR(projected,h,.0015);
            maxError=std::max(maxError,std::abs(projected-h));
            minWalk=std::min(minWalk,.5*city::frontageWidth-std::abs(y));
            minEmbed=std::min(minEmbed,h-o.seat.height+o.seat.embed);
        }
    }
    std::cout<<"props="<<props.size()<<" crossfall="<<slopes<<" min_lane="<<minWalk
             <<" min_embed="<<minEmbed<<" max_error="<<maxError<<" by_type";
    for(auto n:counts) std::cout<<" "<<n;
    std::cout<<'\n';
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
