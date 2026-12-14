#include "game/shop/scene.hpp"
#include "game/highrise/motion.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
void check(bool b,const char *error) {if(!b)throw std::runtime_error(error);}
}
int main(int argc,char **argv) try {
    using namespace omg;
    if(argc!=4) throw std::invalid_argument("assets first count");
    const auto start=std::stoull(argv[2]), count=std::stoull(argv[3]);
    check(count>0,"empty shop sweep");
    for(std::uint64_t i=0;i<count;++i) for(auto type:{shop::Type::Cafe,shop::Type::Store}) {
        const auto seed=start+i;
        const auto generated=shop::generate(type,seed,argv[1],{},static_cast<int>(seed%4));
        shop::validate(generated);
        highrise::Motion walker(generated.scene);
        check(walker.travel("interior") && walker.open(0)==1. && walker.standing(),"entry or glass door blocked");
        check(std::abs(walker.eye().z-walker.feet().z-1.60)<1.e-6,"not at player eye height");
        if(type==shop::Type::Store) {
            highrise::Motion stock(generated.scene);
            check(stock.travel("stock") && stock.open(0)==1. && stock.open(1)==1. &&
                  stock.standing(),"stockroom route or door blocked");
        }
        if(i==0) {
            auto bad=generated;
            const auto &gate=bad.scene.portals.front();
            bad.scene.props.push_back({{{gate.center.x+.50*gate.inward.x+2.*gate.inward.y,
                                         gate.center.y+.50*gate.inward.y-2.*gate.inward.x,1.},
                                        {.20,.20,1.},0,"test_fixture",true,false},"test_fixture",0,0});
            bool rejected=false;
            try {shop::validate(bad);}
            catch(const std::runtime_error &e) {rejected=std::string_view(e.what())=="shop window blocked by tall furniture";}
            check(rejected,"tall window clearance negative control did not fail");
        }
        std::cout<<"seed="<<seed<<" shop="<<(type==shop::Type::Cafe?"cafe":"store")<<" frontage="<<seed%4
                 <<" props="<<generated.scene.props.size()<<" targets="<<generated.reach.size()<<" queue_aisles="
                 <<generated.clear.size()<<" blocked_curtain=0 prop_overlaps=0 reachable=1 entry_door=1\n";
    }
} catch(const std::exception &e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
