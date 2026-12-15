#include "engine/planet/macro_field.hpp"
#include "engine/settlement/global.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numeric>
#include <set>
#include <stdexcept>

int main(int argc,char** argv) try {
    const auto seeds=argc>1?std::stoul(argv[1]):16ul;
    const auto level=argc>2?std::stoul(argv[2]):3ul;
    const auto mode=argc>3?std::stoul(argv[3]):9ul;
    if(seeds<1||seeds>32||level<2||level>6||(mode>5&&mode!=9)) return 2;
    std::cout<<"seed,tier,resolution,candidates,winner,macro_ms,world_plan_ms,macro_score,field_digest,"
                 "plan_id,places,wet_sites,ineligible_sites,traffic_connected_pct,blended_placement_mean,physical_placement_mean\n";
    for(std::uint64_t k=0;k<seeds;++k) for(unsigned tier=0;tier<=5;++tier) {
        if(mode!=9&&tier!=mode) continue;
        omg::city::GlobalConfig cfg;
        cfg.world.seed=74821+k;
        cfg.world.macro=omg::planet::macroOptions(tier);
        cfg.level=unsigned(level);
        cfg.population=24000000;
        const auto start=std::chrono::steady_clock::now();
        omg::planet::prepareMacro(cfg.world);
        const auto plan=omg::city::planSettlements(cfg);
        const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        const auto metrics=cfg.world.field?cfg.world.field->metrics:omg::planet::MacroMetrics{};
        std::size_t wet{},bad{};
        double suitability=0.,physical=0.;
        for(const auto &p:plan.places) {
            const auto sample=omg::planet::sample(cfg.world,p.up);
            if(sample.water>=.5f) ++wet;
            const auto slope=std::tan(std::acos(std::clamp(glm::dot(sample.normal,p.up),.01,1.)));
            if(sample.water>=.1f||sample.height<6.||sample.ice>omg::city::maximumSettlementIce||slope>.11) ++bad;
            const auto &profile=plan.regions.at(p.region);
            suitability+=profile.suitability;
            physical+=std::clamp(std::accumulate(profile.terms.begin(),profile.terms.end(),0.),0.,1.);
        }
        std::vector<unsigned> roots(plan.regions.size()),counts(plan.regions.size());
        std::iota(roots.begin(),roots.end(),0u);
        const auto find=[&](unsigned v){
            while(roots[v]!=v) {roots[v]=roots[roots[v]];v=roots[v];}
            return v;
        };
        for(const auto& road:plan.transport.corridors)
            roots[find(road.a)]=find(road.b);
        for(const auto& c:plan.centers) ++counts[find(c.region)];
        const auto connected=plan.centers.empty()?0.:100.*double(*std::ranges::max_element(counts))/double(plan.centers.size());
        std::cout<<cfg.world.seed<<','<<tier<<','<<(cfg.world.field?cfg.world.field->intervals:0)<<','
                 <<metrics.candidates<<','<<metrics.winner<<','<<metrics.milliseconds<<','<<elapsed<<','
                 <<metrics.score<<','<<metrics.digest<<','<<plan.id<<','<<plan.places.size()<<','<<wet<<','<<bad<<','
                 <<connected<<','<<(plan.places.empty()?0.:suitability/double(plan.places.size()))<<','
                 <<(plan.places.empty()?0.:physical/double(plan.places.size()))<<std::endl;
        if(wet||bad) return 3;
    }
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";return 1;
}
