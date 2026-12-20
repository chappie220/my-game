#include "game/runtime/city_maps.hpp"
#include "game/runtime/nature_maps.hpp"
#include <algorithm>
#include <gtest/gtest.h>

namespace {
using namespace omg::env;
TEST(PlanetCityGen, TwelveMetricScansRetainChannelsAndOrientation) {
    const auto &atlas=cityAtlas();
    atlas.validate();
    EXPECT_TRUE(atlas.albedoMap->srgb);
    EXPECT_FALSE(atlas.normalMap->srgb || atlas.ormMap->srgb);
    ASSERT_EQ(atlas.albedoMap->width,4096u);
    ASSERT_EQ(atlas.albedoMap->height,3072u);
    unsigned slot=0;
    for (auto name:{"asphalt","paver","curb","redBrick","greyBrick","cement",
                    "limestone","stucco","timber","steel","roofGravel","roofTile"}) {
        SCOPED_TRACE(name);
        const auto src=planetMaterial(name,1024);
        unsigned metal=0;
        for(unsigned y=0;y<1024;++y) {
            const unsigned start=y*4096, dest=((slot/4*1024+y)*4096+slot%4*1024)*4;
            auto matches=[&](const auto &a,const auto &b) {
                return std::equal(a->rgba.begin()+start,a->rgba.begin()+start+4096,b->rgba.begin()+dest);
            };
            ASSERT_TRUE(matches(src.albedoMap,atlas.albedoMap));
            ASSERT_TRUE(matches(src.normalMap,atlas.normalMap));
            ASSERT_TRUE(matches(src.ormMap,atlas.ormMap));
            for(unsigned i=start;i<start+4096;i+=4) {
                const auto &v=src.normalMap->rgba;
                ASSERT_NEAR(glm::length(glm::vec3(v[i],v[i+1],v[i+2])/127.5f-1.f),1.f,.01f);
                metal+=src.ormMap->rgba[i+2];
            }
        }
        if(slot==unsigned(CityMap::steel)) EXPECT_GT(metal,128u*1024*1024);
        else EXPECT_EQ(metal,0u);
        ++slot;
    }
}
}
