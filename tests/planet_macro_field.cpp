#include "engine/planet/macro_field.hpp"
#include "tests/heap_probe.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <iostream>
#include <stdexcept>

int main() try {
    using namespace omg::planet;
    const Definition off{1,74821};
    const std::array<std::uint64_t,3> seeds{4,74821,162721};
    for(auto seed:seeds) {
        Definition world=off;
        world.seed=seed;
        std::uint64_t old{};
        unsigned index{};
        for(unsigned tier=1;tier<=5;++tier) {
            world.macro=macroOptions(tier);
            MacroField a,b;
            {
                probe::Window scope;
                buildMacro(world,a);
                buildMacro(world,b);
            }
            if(probe::cpp_calls||probe::c_calls||a.metrics.digest!=b.metrics.digest||
               a.metrics.digest==old||a.metrics.winner>=a.metrics.candidates)
                throw std::runtime_error("macro heap, identity or replay");
            old=a.metrics.digest;
            for(unsigned x=0;x<6;++x) {
                for(const auto y:{Left,Right,Bottom,Top}){
                    const auto first=Tile{x,0,0,0};
                    const auto second=neighbor(first,y);
                    for(unsigned edge=0;edge<=cells;++edge){
                        const auto reach=direction(first,y==Left?0:y==Right?cells:edge,
                            y==Bottom?0:y==Top?cells:edge);
                        const auto local=locate(reach,0);
                        if(local!=first&&local!=second&&edge!=0&&edge!=cells)
                            throw std::runtime_error("unexpected edge face");
                        auto q=a.at(glm::normalize(reach+1e-9*direction(first)));
                        auto p=a.at(glm::normalize(reach+1e-9*direction(second)));
                        if(std::abs(q.meters-p.meters)>1e-3||std::abs(q.moisture-p.moisture)>1e-5||
                           std::abs(q.suitability-p.suitability)>1e-5)
                            throw std::runtime_error("unshared face border");
                    }
                }
            }
            prepareMacro(world);
            if(world.field->metrics.digest!=a.metrics.digest)
                throw std::runtime_error("world chose a different macro field");
            const Patch patch{{index++%6,3,1,3},0};
            auto tile=generate(world,patch);
            for(unsigned k=0;k<tile.collision.size();++k) {
                const auto d=direction(patch.tile,k%(cells+1),k/(cells+1));
                const auto expected=sample(world,d);
                if(std::abs(glm::length(tile.collision[k])-world.radius-expected.height)>1.e-6)
                    throw std::runtime_error("mesh, collisions and point queries diverge");
            }
            std::cout<<seed<<","<<tier<<","<<a.metrics.nodes<<","<<a.metrics.candidates<<","<<a.metrics.digest<<","<<a.metrics.winner<<"\n";
        }
    }
    auto world=off;
    world.macro=macroOptions(3);
    prepareMacro(world);
    const auto d=direction({0,1,0,0});
    auto saved=world;
    saved.macro={};
    if(!saved.field || sample(saved,d).height!=sample(off,d).height ||
       sample(saved,d).color!=sample(off,d).color || saved.key()!=off.key())
        throw std::runtime_error("stale field reinterpreted off world");
    world.macro={};
    prepareMacro(world);
    if (world.field || world.key()!=off.key() ||
        generate(world,{{0,1,0,0},0}).checksum!=generate(off,{{0,1,0,0},0}).checksum)
        throw std::runtime_error("off control changed");
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';return 1;
}
