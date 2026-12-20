#include "engine/planet/coordinates.hpp"
#include "engine/terrain/collision.hpp"
#include "engine/terrain/hydrograph.hpp"
#include "game/runtime/foliage.hpp"
#include "game/runtime/ground_cover.hpp"
#include "game/runtime/nature_assets.hpp"
#include "game/runtime/nature_maps.hpp"
#include "game/runtime/surface_maps.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <iostream>
#include <set>

namespace {
using namespace omg;
using namespace omg::env;
using namespace omg::planet;

const Definition def{};
constexpr Local mild{292., .56, 0., .4, .61, .58, .03, 101325., 420., {}};
const auto origin = locate({-.2035210376, .3498218489, .9144418305},19);
bool tree(Element kind) { return kind == Element::canopy || kind == Element::secondary; }

TEST(PlanetNature, RawPngAndLinearChannels) {
    const auto &atlas = planetGround();
    ASSERT_EQ(atlas.normalMap->width,2048u);
    ASSERT_EQ(atlas.normalMap->height,4096u);
    atlas.validate();
    EXPECT_TRUE(atlas.albedoMap->srgb);
    const auto moss = planetMaterial("mossy",512);
    for (unsigned i = 0; i <= unsigned(env::Surface::count); ++i) {
        const auto m = i == unsigned(env::Surface::count) ? moss : natureMaterial(env::Surface(i));
        EXPECT_TRUE(m.albedoMap->srgb);
        EXPECT_FALSE(m.normalMap->srgb);
        EXPECT_FALSE(m.ormMap->srgb);
        const auto &n = m.normalMap->rgba;
        for (size_t j = 0; j < n.size(); j += 4) {
            auto axis = glm::vec3(n[j],n[j+1],n[j+2])/127.5f-1.f;
            ASSERT_NEAR(glm::length(axis),1.f,.01f);
            ASSERT_EQ(m.ormMap->rgba[j+2],0u);
        }
    }
    namespace fs = std::filesystem;
    const fs::path recipe = fs::path(OMG_POLYHAVEN_DIR)/"grass";
    const auto tmp = fs::current_path()/"nature-missing-data";
    ASSERT_TRUE(fs::create_directory(tmp));
    EXPECT_THROW(readNatureMaps(tmp,512,true),std::runtime_error);
    fs::copy_file(recipe/"orm.png",tmp/"albedo.png");
    fs::copy_file(recipe/"normal.png",tmp/"normal.png");
    fs::copy_file(recipe/"orm.png",tmp/"orm.png");
    EXPECT_THROW(readNatureMaps(tmp,512,true),std::runtime_error);
    fs::copy_file(recipe/"albedo.png",tmp/"albedo.png",fs::copy_options::overwrite_existing);
    fs::resize_file(tmp/"orm.png",110);
    EXPECT_THROW(readNatureMaps(tmp,512,true),std::runtime_error);
    fs::remove_all(tmp);
}

TEST(PlanetNature, AllTerrainChartsKeepLinearHeightAndOrientation) {
    const auto &atlas = planetGround();
    unsigned slot = 0;
    for (auto name : {"meadow", "forest", "shore", "scree", "loam", "cliff", "snow", "wetSand"}) {
        SCOPED_TRACE(name);
        const auto src = planetMaterial(name,1024);
        const auto &data = src.ormMap->rgba;
        const auto &normal = src.normalMap->rgba;
        double x = 0, y = 0;
        unsigned low = 255, high = 0;
        for (unsigned row=0; row<1024; ++row) {
            const unsigned start = 4096*row;
            const unsigned dest = 4*((1024*(slot/2)+row)*2048+1024*(slot%2));
            auto matches = [&](const auto &a,const auto &b) {
                return std::equal(a->rgba.begin()+start,a->rgba.begin()+start+4096,b->rgba.begin()+dest);
            };
            ASSERT_TRUE(matches(src.albedoMap,atlas.albedoMap));
            ASSERT_TRUE(matches(src.normalMap,atlas.normalMap));
            ASSERT_TRUE(matches(src.ormMap,atlas.ormMap));
            if (!row || row==1023) continue;
            for (unsigned i=start+4;i<start+4092;i+=4) {
                low = std::min(low,unsigned(data[i+3]));
                high = std::max(high,unsigned(data[i+3]));
                x += (normal[i]-127.5)*(data[i-1]-data[i+7]);
                y += (normal[i+1]-127.5)*(data[i+3-4096]-data[i+3+4096]);
            }
        }
        EXPECT_LT(low,8u);
        EXPECT_GT(high,247u);
        EXPECT_GT(x,0.);
        EXPECT_GT(y,0.);
        ++slot;
    }
}

TEST(PlanetNature, ClimateGridGeologyAndSignedOceanBed) {
    const auto shore = unitDirection({.781598263005491,-.083908587027065,-.618112857243660});
    unsigned wet=0, dry=0;
    for (auto up : {shore, unitDirection({-.232343134709533,-.084065219742291,.968994172625939})}) {
        const auto tile = locate(up,19);
        const auto active = generateHydraulic(def,{tile});
        const auto flight = generateFlight(def,{tile});
        for (unsigned i=0; i<active.mesh.vertices.size(); ++i) {
            const auto &v = active.mesh.vertices[i];
            const unsigned u=unsigned(-1.f-v.uv.x), w=unsigned(v.uv.y);
            const unsigned a=i%(cells+1), b=i/(cells+1);
            ASSERT_EQ(u&31u,a);
            ASSERT_EQ(w&31u,b);
            const auto geo=sample(def,direction(tile,a,b));
            ASSERT_NEAR(((u>>5)&31u)/31.,geo.rock,.017);
            ASSERT_NEAR(((u>>10)&31u)/31.,geo.soil,.017);
            ASSERT_NEAR(((u>>15)&31u)/31.,geo.sand,.017);
            ASSERT_NEAR((u>>20)/15.,geo.ice,.034);
            ASSERT_NEAR(((w>>5)&31u)/31.,geo.gravel,.017);
            ASSERT_NEAR(((w>>10)&31u)/31.,geo.vegetation,.017);
            ASSERT_NEAR(((w>>15)&31u)/31.,geo.incision,.017);
            ASSERT_NEAR((w>>20)/15.,geo.snow,.034);
            ASSERT_EQ(v.uv,flight.mesh.vertices[i].uv);
            if (up != shore) continue;
            const double height=glm::length(active.collision[i])-def.radius;
            EXPECT_NEAR((v.metalRough.y-1.)*65536.,height,.004);
            wet += height<0;
            dry += height>0;
        }
    }
    EXPECT_GT(wet,0u);
    EXPECT_GT(dry,0u);
}

TEST(PlanetNature, SixDistinctPairedForms) {
    for (unsigned i=0; i<8; ++i) {
        std::set<std::array<float,6>> shapes;
        for (unsigned variant=0; variant<6; ++variant) {
            auto proto = i == 7 ? Geometry{sedgeMesh(variant),sedgeMesh(variant,false)}
                                : Foliage::geometry(Element(i),variant);
            EXPECT_GT(proto.mesh->indices.size(),proto.distant->indices.size());
            const auto &b = proto.mesh->bounds;
            shapes.insert({b.minimum.x,b.minimum.y,b.minimum.z,b.maximum.x,b.maximum.y,b.maximum.z});
            for (const auto &mesh : {proto.mesh,proto.distant}) {
                for (const auto &v : mesh->vertices) {
                    ASSERT_NEAR(glm::length(v.normal),1.f,1e-4f);
                    ASSERT_NEAR(glm::length(glm::vec3(v.tangent)),1.f,1e-4f);
                    ASSERT_NEAR(glm::dot(v.normal,glm::vec3(v.tangent)),0.f,1e-4f);
                }
                for (size_t j=0; j<mesh->indices.size(); j+=3) {
                    const auto &a = mesh->vertices[mesh->indices[j]];
                    const auto &b1 = mesh->vertices[mesh->indices[j+1]];
                    const auto &c = mesh->vertices[mesh->indices[j+2]];
                    ASSERT_GT(glm::dot(glm::cross(b1.position-a.position,c.position-a.position),
                                       a.normal+b1.normal+c.normal),0);
                }
            }
        }
        EXPECT_EQ(shapes.size(),6u) << i;
    }
}

void separation(Stand &all) {
    // Sweep a world-space slab across every patch and face at once.
    std::ranges::sort(all,{},[](const auto &s) { return s.position.x; });
    for (size_t i=0; i<all.size(); ++i) {
        const auto &a = all[i];
        ASSERT_LT(a.radius,2.1);
        for (size_t j=i+1; j<all.size() && all[j].position.x-a.position.x < 4.2; ++j) {
            const auto &b = all[j];
            ASSERT_GE(glm::distance(a.position,b.position),a.radius+b.radius);
        }
    }
}

TEST(PlanetNature, StitchedLandscape) {
    constexpr unsigned side = 32;
    std::vector<Lease> tiles;
    for (unsigned i=0; i<side*side; ++i) {
        Tile patch{origin.face,19,origin.x+i%side,origin.y+i/side};
        tiles.push_back(std::make_shared<const Terrain>(generateHydraulic(def,{patch,i%16})));
    }
    for (auto i : {side-1,side*(side-1)})
        ASSERT_GT(glm::distance(tiles.front()->origin,tiles[i]->origin),500.);
    Stand all;
    unsigned logs=0, trees=0, stones=0, buried=0;
    std::array<unsigned,6> forms{};
    for (const auto &tile : tiles) {
        const auto cell = tile->patch.tile;
        auto stand = diffusionNature(def,*tile,cell,mild,{},1,tiles);
        auto thin = diffusionNature(def,*tile,cell,mild,{},.24f,tiles);
        Stand filtered;
        for (const auto &s : stand) {
            const auto up = glm::normalize(s.position);
            const auto land = sample(def,up);
            const auto seat = ground(def,*tile,up).value();
            ASSERT_LT(glm::distance(s.position,seat.position),1.e-6);
            ASSERT_EQ(locate(up,19),cell);
            const auto model = specimenModel(s,s.position,1);
            ASSERT_LT(glm::dot(D(model[3]),seat.normal),0.);
            if (s.kind != Element::rock && s.kind != Element::boulder) {
                ASSERT_FALSE(waterColumn(def,up,land));
            } else {
                ++stones;
                ASSERT_GE(s.burial/s.scale+.01001f,.9f*.25f);
                ASSERT_LE(s.burial/s.scale+.01f,.9f*.45f);
            }
            if (tree(s.kind)) {
                ++trees;
                ASSERT_LT(land.rock,.48f);
                ASSERT_LE(land.ice,.02f);
                ASSERT_GT(glm::dot(up,glm::normalize(D(model[1]))),.999);
                if (s.priority < .24f) filtered.push_back(s);
            }
            if (s.kind == Element::log) {
                ++logs;
                for (float x : {-1.1f,1.1f}) {
                    const auto end = s.position + D(model*glm::vec4(x,0,0,1));
                    auto owner = locate(end,19);
                    auto found = std::ranges::find(tiles,owner,[](const Lease &l) {return l->patch.tile;});
                    ASSERT_NE(found,tiles.end());
                    const auto support = ground(def,**found,end).value();
                    ASSERT_LE(glm::dot(up,end-support.position),0.);
                }
            }
            if (tree(s.kind) || s.kind == Element::rock || s.kind == Element::boulder || s.kind == Element::log) {
                // Probe the rendered support vertices too, including both actual end rims.
                const auto &proto = Foliage::geometry(s.kind,s.variant);
                for (const auto &mesh : {proto.mesh,proto.distant}) {
                    std::array<glm::vec3,2> bottom{glm::vec3(1.e3f),glm::vec3(1.e3f)};
                    for (const auto &v : mesh->vertices) {
                        if (s.kind == Element::log && std::abs(v.position.x)<1.04f) continue;
                        auto &low = bottom[s.kind == Element::log && v.position.x>0];
                        if (low.y > v.position.y) low=v.position;
                    }
                    for (unsigned k=0; k<(s.kind==Element::log ? 2u : 1u); ++k) {
                        const auto point = s.position + D(model*glm::vec4(bottom[k],1));
                        const auto owner = locate(point,19);
                        if (owner.face!=origin.face || owner.x-origin.x>=side || owner.y-origin.y>=side)
                            continue; // outer rim of the finite survey
                        const auto &groundTile = tiles[(owner.y-origin.y)*side+owner.x-origin.x];
                        const auto contact = ground(def,*groundTile,point).value();
                        ASSERT_LE(glm::dot(up,point-contact.position),0.) << int(s.kind) << " v" << s.variant;
                        ++buried;
                    }
                }
            }
            ++forms.at(s.variant);
        }
        ASSERT_EQ(filtered,thin);
        all.insert(all.end(),stand.begin(),stand.end());
    }
    std::cout<<"samples="<<all.size()<<" trees="<<trees<<" minerals="<<stones<<" logs="<<logs<<" buried="<<buried<<" variants=";
    for (auto n : forms) {
        std::cout<<n<<" ";
        EXPECT_GT(n,all.size()/14);
        EXPECT_LT(n,all.size()/3);
    }
    std::cout<<'\n';
    ASSERT_GE(all.size(),5000u);
    EXPECT_GT(buried,trees+stones+logs);
    ASSERT_GT(std::min({trees,stones,logs}),100u);
    separation(all);
}

TEST(PlanetNature, MarineIceAndExposedRock) {
    // Seek real substrate extremes using the same seed as the runtime.
    unsigned ocean = 0, ice = 0, stone = 0, beach = 0;
    for (unsigned i=0; i<35000 && std::min({ocean,ice,stone,beach})<4; ++i) {
        const double y = 2.*((i*73u)%997)/996.-1.;
        const double r = std::sqrt(1.-y*y);
        const Tile cell = locate({r*std::cos(i*2.4),y,r*std::sin(i*2.4)},19);
        const auto samplePoint = sample(def,direction(cell));
        if (ocean<4 && samplePoint.height==0) ++ocean;
        else if (ice<4 && samplePoint.ice>.4f) ++ice;
        else if (stone<4 && samplePoint.rock>.48f) ++stone;
        else if (beach<4 && samplePoint.sand>.55f) ++beach;
        else continue;
        auto terrain=generateHydraulic(def,{cell});
        for (const auto &s : diffusionNature(def,terrain,cell,mild)) {
            const auto up=glm::normalize(s.position);
            const auto land=sample(def,up);
            if (land.rock>=.48f || land.ice>.02f || land.sand>.45f)
                EXPECT_FALSE(tree(s.kind));
            if (s.kind!=Element::boulder && s.kind!=Element::rock)
                EXPECT_FALSE(waterColumn(def,up,land));
        }
        for (const auto &g : groundCover(def,terrain,mild,{})) {
            const auto up=glm::normalize(g.position);
            const auto land=sample(def,up);
            ASSERT_FALSE(waterColumn(def,up,land));
            ASSERT_LE(land.snow+land.ice,.1f);
            if (land.sand>.45f) ASSERT_EQ(g.variant,5u);
        }
    }
    EXPECT_EQ(std::min({ocean,ice,stone,beach}),4u)
        << "sea="<<ocean<<" ice="<<ice<<" bare="<<stone<<" beach="<<beach;
}

TEST(PlanetNature, CrossFaceCompetition) {
    Stand all;
    unsigned pairs=0;
    for (unsigned i=0; i<200 && pairs<32; ++i) {
        Tile west{4,19,(1u<<19)-1,120000+i*1234};
        auto east = neighbor(west,Right);
        ASSERT_NE(west.face,east.face);
        if (sample(def,direction(west)).soil<.2) continue;
        auto a = diffusionNature(def,generate(def,{west}),west,mild);
        auto b = diffusionNature(def,generate(def,{east}),east,mild);
        if (a.empty() || b.empty()) continue;
        ++pairs;
        all.insert(all.end(),a.begin(),a.end());
        all.insert(all.end(),b.begin(),b.end());
    }
    EXPECT_GE(pairs,6u);
    std::cout<<"cross-face pairs="<<pairs<<" specimens="<<all.size()<<'\n';
    separation(all);
}

TEST(PlanetNature, DistantRanksFillAllResidues) {
    // Project 800 m of canopy on real coarser LOD triangles.
    std::array<unsigned,64> residues{};
    unsigned kept=0;
    const auto eye=direction(origin);
    for (unsigned j=0; j<6; ++j)
        for (unsigned i=0; i<6; ++i) {
            const Tile parent{origin.face,16,origin.x/8+i,origin.y/8+j};
            const auto mesh = generate(def,{parent});
            for (unsigned k=0; k<64; ++k) {
                Tile t{parent.face,19,parent.x*8+k%8,parent.y*8+k/8};
                const auto distance=def.radius*glm::distance(eye,direction(t));
                if (distance<200 || distance>800) continue;
                for (auto &s : diffusionNature(def,mesh,t,mild,{},.9f)) {
                    if (s.priority < canopyDensity(glm::distance(eye,glm::normalize(s.position))*def.radius)) {
                        ++residues[k];
                        ++kept;
                    }
                }
            }
        }
    std::cout<<"far trees="<<kept<<" residues="<<std::ranges::count_if(residues,[](auto n){return n!=0;})<<"\n";
    EXPECT_GT(kept,200u);
    EXPECT_GE(std::ranges::count_if(residues,[](auto n){return n!=0;}),60);
    EXPECT_LT(*std::ranges::max_element(residues),kept/12);
}

TEST(PlanetNature, GrassWithoutParentAndWorkerOrder) {
    std::vector<Lease> cover;
    for (unsigned i=0; i<9; ++i) {
        Tile cell{origin.face,19,origin.x+i%3,origin.y+i/3};
        auto tile = std::make_shared<const Terrain>(generateHydraulic(def,{cell}));
        const auto grass = groundCover(def,*tile,mild,{});
        EXPECT_EQ(grass,groundCover(def,*tile,mild,{}));
        ASSERT_GT(grass.size(),120u);
        unsigned edge=0;
        for (const auto &g : grass) {
            const auto up = glm::normalize(g.position);
            ASSERT_FALSE(waterColumn(def,up));
            if (glm::distance(g.position,tile->origin)>9.) ++edge;
        }
        EXPECT_GT(edge,50u);
        cover.push_back(tile);
    }
    World world(def);
    world.advance(30);
    auto render = [&](unsigned jobs, bool approach = false) {
        Foliage foliage;
        TaskSystem tasks(jobs);
        Frame frame;
        frame.viewProjection=glm::scale(glm::mat4(1.f),glm::vec3(.01f));
        frame.viewProjection[3].z=.5;
        if (approach) {
            auto clear = frame;
            const auto axis = Tangent::at(cover[4]->origin).axes[0];
            foliage.draw(clear,world,def,cover,cover[4]->origin+105.*axis,tasks,glm::mat4(1),{});
        }
        foliage.draw(frame,world,def,cover,cover[4]->origin,tasks,glm::mat4(1),{});
        std::vector<glm::mat4> result;
        for (auto &draw : frame.draws) result.insert(result.end(),draw.instances->begin(),draw.instances->end());
        return result;
    };
    const auto first=render(1);
    EXPECT_FALSE(first.empty());
    std::ranges::reverse(cover);
    EXPECT_EQ(first,render(4));
    EXPECT_EQ(first,render(3,true));
    world.advance(1);
    EXPECT_EQ(first,render(2));
}
} // namespace
