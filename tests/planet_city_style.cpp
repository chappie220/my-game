#include "engine/settlement/global.hpp"
#include "engine/settlement/stream.hpp"
#include "game/settlement/walkable_facade.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <set>

namespace {
using namespace omg;
namespace w = settlement::walkable;
TEST(PlanetCityGen, DistrictReorderingKeepsProgramAndFrontDoors) {
    std::set<std::u32string_view> signs;
    std::set<unsigned> balconies, crowns, materials;
    for(unsigned seed=0;seed<64;++seed) {
        const auto place=city::derive(seed,251);
        auto district=w::plan(seed);
        std::map<city::Id,std::vector<w::FacadePart>> first;
        for(const auto &p:district.parcels)
            first.emplace(p.id,w::exterior(p,place));
        std::ranges::reverse(district.parcels);
        std::set<std::u32string_view> street;
        for(const auto &p:district.parcels) {
            auto style=w::facadeStyle(p,place);
            materials.insert(style.wall);
            crowns.insert(style.crown);
            if(p.kind==w::Kind::MixedUse) balconies.insert(style.balcony);
            const auto parts=w::exterior(p,place);
            ASSERT_EQ(parts.size(),first.at(p.id).size());
            for(size_t i=0;i<parts.size();++i) {
                const auto &a=parts[i], &b=first.at(p.id)[i];
                ASSERT_TRUE(a.finish==b.finish && a.center.x==b.center.x && a.center.y==b.center.y &&
                            a.center.z==b.center.z && a.half.x==b.half.x && a.half.y==b.half.y &&
                            a.half.z==b.half.z && a.awning==b.awning);
                ASSERT_TRUE(a.half.x>0 && a.half.y>0 && a.half.z>0);
                if(a.awning) EXPECT_GE(a.center.z-a.half.z,2.45);
                using enum w::Finish;
                if(a.finish==CafeSign || a.finish==StoreSign || a.finish==ResidenceSign || a.finish==OfficeSign) {
                    auto label=w::lettering(p,place,a.finish);
                    ASSERT_TRUE(street.insert(label.text).second);
                    signs.insert(label.text);
                }
            }
            // Keep both shop doors and the residence at the original reveals.
            unsigned entrances=0;
            for(const auto &v:w::exterior(p)) {
                if(v.finish!=w::Finish::Door && v.finish!=w::Finish::Storefront) continue;
                if(std::abs(v.center.z-v.half.z)>.001) continue;
                ++entrances;
                ASSERT_TRUE(std::ranges::any_of(parts,[&](const auto &a) {
                    return a.finish==v.finish && a.center.x==v.center.x && a.center.y==v.center.y &&
                           a.center.z==v.center.z && a.half.x==v.half.x;
                }));
            }
            EXPECT_EQ(entrances,p.kind==w::Kind::MixedUse?3u:1u);
        }
        ASSERT_EQ(street.size(),9u);
    }
    EXPECT_GE(signs.size(),34u);
    EXPECT_EQ(balconies.size(),4u);
    EXPECT_EQ(crowns.size(),4u);
    EXPECT_GE(materials.size(),7u);
    std::cout << "districts=64 addresses=448 sign_names=" << signs.size()
              << " upper_materials=" << materials.size() << '\n';
}

TEST(PlanetCityGen, SurveyPreservesGlazingAndDiversifiesRoofAndMaterial) {
    const auto world=city::planSettlements({});
    const auto place=std::ranges::max_element(world.places,{},&city::Place::residents);
    ASSERT_NE(place,world.places.end());
    city::Request request{};
    request.config=world.local(place->id);
    request.deferPavement=true;
    auto survey=city::generate(request);
    std::map<int,size_t> finishes;
    size_t varied=0;
    for(const auto &b:survey.buildings) {
        const auto original=city::buildingMesh(b,true);
        const auto active=city::buildingMesh(b,true,place->id);
        const auto replay=city::buildingMesh(b,true,place->id);
        ASSERT_EQ(active.indices,replay.indices);
        ASSERT_EQ(active.vertices.size(),replay.vertices.size());
        size_t next=0;
        std::map<int,size_t> walls;
        for(size_t i=0;i<active.vertices.size();++i) {
            const auto &a=active.vertices[i], &r=replay.vertices[i];
            ASSERT_TRUE(a.position==r.position && a.albedo==r.albedo &&
                        a.uv==r.uv && a.metalRough==r.metalRough);
            if(a.metalRough.y<0) {
                while(next<original.vertices.size() && original.vertices[next].metalRough.y>=0) ++next;
                ASSERT_LT(next,original.vertices.size());
                const auto &g=original.vertices[next++];
                ASSERT_TRUE(g.position==a.position && g.uv==a.uv && g.metalRough==a.metalRough);
            } else {
                const int slot=int(a.metalRough.y)-33;
                ASSERT_TRUE(slot>=3 && slot<=11);
                ASSERT_NEAR(glm::dot(a.normal,glm::vec3(a.tangent)),0.f,1.e-4f);
                if(slot<=8) ++walls[slot];
            }
        }
        for(;next<original.vertices.size();++next) ASSERT_GE(original.vertices[next].metalRough.y,0);
        ASSERT_FALSE(walls.empty());
        ++finishes[std::ranges::max_element(walls,{},[](const auto &x){return x.second;})->first];
        varied+=active.vertices.size()!=original.vertices.size();
    }
    std::cout << "survey_buildings=" << survey.buildings.size() << " modified_roofs=" << varied
              << " dominant_wall_finishes=" << finishes.size() << '\n';
    ASSERT_GT(varied,0u);
    EXPECT_GE(finishes.size(),4u);
    for(auto [slot,count]:finishes) EXPECT_LT(count*2,survey.buildings.size()) << slot;
}
}
