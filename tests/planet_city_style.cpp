#include "engine/settlement/global.hpp"
#include "engine/settlement/stream.hpp"
#include "game/settlement/walkable_facade.hpp"
#include "game/highrise/planet_office.hpp"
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

TEST(PlanetGlazing, CoreRetailPiersAndBlindReturns) {
    unsigned buildings=0, blind=0;
    double houseArea=0.,houseGlass=0.,mixedArea=0.,mixedGlass=0.;
    auto area=[](const w::FacadePart &p) {
        using enum w::Finish;
        if(p.finish!=Window && p.finish!=Storefront && p.finish!=Patio) return 0.;
        // Exclude skylights and entry leaves.
        if(p.half.z<.04 || p.center.z==p.half.z) return 0.;
        return 4.*p.half.z*std::max(p.half.x,p.half.y);
    };
    for(unsigned seed=0;seed<64;++seed) {
        const auto place=city::derive(seed,251);
        const auto district=w::plan(seed);
        for(const auto &parcel:district.parcels) {
            const bool shop=parcel.kind==w::Kind::Cafe || parcel.kind==w::Kind::Store;
            const bool mixed=parcel.kind==w::Kind::MixedUse;
            unsigned sides[2]{},front=0;
            double glass=0.;
            for(const auto &p:w::exterior(parcel,place)) {
                const auto pane=area(p);
                if(!pane) continue;
                glass+=pane;
                const bool side=p.half.x<p.half.y;
                const bool frontage=!side && p.center.y<0;
                if(frontage) ++front;
                if(p.finish==w::Finish::Storefront || shop || (mixed && p.center.z<3.60))
                    ASSERT_TRUE(frontage);
                if(side) {
                    ++sides[p.center.x>0];
                    EXPECT_GE(p.center.z-p.half.z,1.25);
                    EXPECT_LT(p.half.y,.85);
                }
            }
            ASSERT_GT(front,0u);
            ASSERT_TRUE(!sides[0] || !sides[1]);
            if(!shop) EXPECT_GT(sides[0]+sides[1],0u);
            blind+=unsigned(!sides[0])+unsigned(!sides[1]);
            // Gross outer wall area including the slab edge, excluding the
            // parapet and the foundation. The house steps back upstairs.
            if(parcel.kind==w::Kind::HillsideHouse) {
                const auto a=parcel.seed;
                const double width=11.+.05*double(a%10), depth=9.25+.05*double((a*17)%6);
                const double upper=7.15+.025*double((a*23)%5);
                houseArea+=2*(width+depth)*3.05+2*(width+upper)*2.85;
                houseGlass+=glass;
            }
            if(mixed) {
                mixedArea+=2*(31.2+22.)*3.60+2*(31.2+21.8)*(parcel.floors-1)*2.97;
                mixedGlass+=glass;
            }
            ++buildings;
        }
    }
    for(double ratio:{houseGlass/houseArea,mixedGlass/mixedArea}) {
        EXPECT_GE(ratio,.15);
        EXPECT_LE(ratio,.30);
    }
    std::cout << "core addresses=" << buildings << " solid returns=" << blind
              << " house WWR=" << houseGlass/houseArea << " mixed WWR=" << mixedGlass/mixedArea << '\n';
}

TEST(PlanetGlazing, OccupiedOfficeSharesEveryDistantWindow) {
    for(unsigned seed=0;seed<64;++seed) {
        const auto place=city::derive(seed,251);
        auto district=w::plan(seed);
        const auto office=std::ranges::find(district.parcels,w::Kind::HighRise,&w::Parcel::kind);
        ASSERT_NE(office,district.parcels.end());
        auto skin=w::exterior(*office,place);
        std::erase_if(skin,[](const auto &p) {
            return p.finish!=w::Finish::Window || p.half.z<.04; // omit roof lights
        });
        ASSERT_GT(skin.size(),0u);
        highrise::Scene live;
        live.mode=highrise::Mode::Office;
        live.floors=office->floors;
        live.portals.push_back({{0,-11,0},{0,1,0},2.4,2.55,highrise::Kind::Entrance,0,-1,-1,0});
        const auto style=w::facadeStyle(*office,place);
        for(int level=0;level<live.floors;++level)
            highrise::officeFacade(live,level,style);
        auto same=[](const auto &a,const auto &b) {
            return std::abs(a.x-b.x)<1e-6 && std::abs(a.y-b.y)<1e-6 && std::abs(a.z-b.z)<1e-6;
        };
        for(const auto &box:live.shell) {
            ASSERT_TRUE(box.solid);
            ASSERT_TRUE(box.half.x>0 && box.half.y>0 && box.half.z>0);
            if(box.center.y<-10.7 && box.center.z-box.half.z<2.55-1e-6)
                ASSERT_GE(std::abs(box.center.x)-box.half.x,1.20-1e-6);
            if(box.material!="curtain") continue;
            ASSERT_EQ(std::erase_if(skin,[&](const auto &p) {
                return same(p.center,box.center) && same(p.half,box.half);
            }),1u);
        }
        EXPECT_TRUE(skin.empty());
    }
}

TEST(PlanetCityGen, SurveyPreservesGlazingAndDiversifiesRoofAndMaterial) {
    const auto world=city::planSettlements({});
    const auto place=std::ranges::max_element(world.places,{},&city::Place::residents);
    ASSERT_NE(place,world.places.end());
    city::Request request{};
    request.config=world.local(place->id);
    request.deferPavement=true;
    request.planetFacades=true;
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
