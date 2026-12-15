#include "game/settlement/walkable_props.hpp"
#include <iostream>
#include <stdexcept>
using namespace omg::settlement::walkable;
int main() try {
    for(std::uint64_t seed=0;seed<256;++seed) {
        auto p=plan(seed);
        auto a=streetProps(p,seed),b=streetProps(p,seed);
        if(!streetPropValid(p,a)||a.size()!=b.size()||a.size()<9) throw std::runtime_error("invalid street scene");
        unsigned lamps=0,trees=0,seats=0;
        for(std::size_t i=0;i<a.size();++i) {
            if(a[i].parts.size()!=b[i].parts.size()||a[i].center.x!=b[i].center.x||a[i].center.y!=b[i].center.y)
                throw std::runtime_error("repeat changed street scene");
            for(std::size_t j=0;j<a[i].parts.size();++j) {
                const auto &x=a[i].parts[j],&y=b[i].parts[j];
                if(x.center.x!=y.center.x||x.center.y!=y.center.y||x.center.z!=y.center.z||
                   x.half.x!=y.half.x||x.half.y!=y.half.y||x.half.z!=y.half.z||x.mesh!=y.mesh||x.material!=y.material)
                    throw std::runtime_error("repeat changed render part");
                lamps+=x.material==PropMaterial::LampGlow;
                trees+=x.material==PropMaterial::Leaves;
                seats+=x.material==PropMaterial::Seat;
            }
        }
        if(!lamps||!trees||!seats) throw std::runtime_error("street prop category missing");
    }
    std::cout<<"PASS 256 deterministic street scenes: 1.5m clear lane, reserved entries, glazing sight corridors and crossing, 0 prop overlaps\n";
} catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
