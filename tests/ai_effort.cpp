#include "engine/hillside/floor_effort.hpp"
#include "engine/hillside/furnish/layout_effort.hpp"
#include "game/shop/scene.hpp"
#include "heap_probe.hpp"

#include <bit>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <cstring>
#include <string>

namespace {
using namespace omg;
using Clock=std::chrono::steady_clock;
void check(bool pass,const char *msg) { if(!pass) throw std::runtime_error(msg); }
void no_heap() { check(probe::cpp_calls==0 && probe::c_calls==0,"allocation in inference or candidate scoring"); }
void mix(std::uint64_t &h,std::uint64_t bits) {
    for(int i=0;i<8;++i) { h=(h^(bits&255))*1099511628211ULL; bits>>=8; }
}
template <std::size_t N> bool same(const std::array<float,N> &a,const std::array<float,N> &b) {
    return std::memcmp(a.data(),b.data(),N*sizeof(float))==0;
}
void hash(std::uint64_t &h,std::span<const float> row) {
    for(float f:row) mix(h,std::bit_cast<std::uint32_t>(f));
}
struct Stats {
    double ms{},move{},score{};
    unsigned count{},reachable{},overlap{};
    std::uint64_t digest=14695981039346656037ULL;
    void report(std::string_view tier,const char *group) const {
        std::cout<<tier<<','<<group<<','<<count<<','<<ms/count<<','<<move/count<<','<<score/count<<','
                 <<overlap<<','<<reachable<<','<<std::hex<<digest<<std::dec<<'\n';
    }
};
}
int main(int argc,char **argv) try {
    using namespace omg;
    check(argc == 3,"usage: omg_ai_effort_tests assets seed_count");
    const auto assets=std::filesystem::path(argv[1]);
    const unsigned n=static_cast<unsigned>(std::stoul(argv[2]));
    check(n>0 && n<=256,"invalid sample count");
    std::cout<<"tier,group,count,mean_ms,mean_projection_displacement_m,mean_layout_score,overlaps,reachable,hash\n";
    for (std::size_t i=0; i<dit::effort_names.size(); ++i) {
        const auto effort=static_cast<dit::Effort>(i);
        dit::EffortScope scope(effort);
        dit::NetworkLease a(assets/"hillside/a/dit_fp32.bin");
        dit::NetworkLease b(assets/"hillside/b/dit_fp32.bin");
        dit::NetworkLease c(assets/"highrise/commercial/commercial.bin");
        std::array<float,112> floor{}, again{};
        const home::Program prog{};
        const auto cond=home::condition(prog);
        {
            probe::Window w;
            home::sample_plan(a,cond,4,floor,prog);
            home::sample_plan(a,cond,4,again,prog);
        }
        no_heap(); check(same(floor,again),"Stage A replay mismatch");
        auto house=home::project_ground(prog,floor);
        const auto upper=home::upper_condition(house);
        {
            probe::Window w;
            home::sample_plan(a,upper,4,floor,prog,&house);
            home::sample_plan(a,upper,4,again,prog,&house);
        }
        no_heap(); check(same(floor,again),"Stage A upper replay mismatch");
        home::project_upper(house,floor);
        check(home::valid(house),"invalid Stage A design");
        Stats homes, retail;
        hash(homes.digest,floor);
        for(unsigned seed=0;seed<n;++seed) {
            const bool living=seed%2==0;
            const layout::Room room{0.,0.,living?6.15:4.0,living?5.55:3.9,0.,
                living?home::LIVING_DINING:home::MASTER_BEDROOM,
                {{-1.,living?-2.775:-1.95,0,1.,1.}}};
            std::array<float,648> x{},y{};
            const auto t=Clock::now();
            {
                probe::Window w;
                layout::sample_furniture(b,room,seed,x);
            }
            homes.ms+=std::chrono::duration<double,std::milli>(Clock::now()-t).count();
            no_heap();
            if (seed==0 || seed==n-1) {
                dit::NetworkLease fresh(assets/"hillside/b/dit_fp32.bin");
                { probe::Window w; layout::sample_furniture(fresh,room,seed,y); }
                no_heap(); check(same(x,y),"Stage B replay mismatch");
            }
            hash(homes.digest,x);
            const auto proj=layout::decode(room,x);
            const auto ok=layout::validate(room,proj.items);
            if(!ok.ok) throw std::runtime_error(ok.reason);
            const auto q=layout::score_projected(room,proj,std::pmr::get_default_resource());
            homes.move+=q.displacement; homes.score+=q.score;
            ++homes.count; ++homes.reachable;
            for(const auto &p:proj.items) {
                for(double v:{p.x,p.y,p.z,p.fx,p.fy}) mix(homes.digest,std::bit_cast<std::uint64_t>(v));
                mix(homes.digest,static_cast<unsigned>(p.cat));
            }
            const auto type=seed%2==0?shop::Type::Cafe:shop::Type::Store;
            shop::Tokens tokens{}, repeat{};
            const auto ct=Clock::now();
            { probe::Window w; shop::sample_tokens(c,type,seed,tokens); }
            retail.ms+=std::chrono::duration<double,std::milli>(Clock::now()-ct).count();
            no_heap();
            if(seed==0 || seed==n-1) {
                dit::NetworkLease fresh(assets/"highrise/commercial/commercial.bin");
                { probe::Window w; shop::sample_tokens(fresh,type,seed,repeat); }
                no_heap(); check(same(tokens,repeat),"retail replay mismatch");
            }
            hash(retail.digest,tokens);
            const auto commercial=shop::measure_tokens(type,tokens);
            retail.move+=commercial.displacement; retail.score+=commercial.score();
            const auto shop=shop::generate(type,seed,assets,{},int(seed%4));
            shop::validate(shop);
            ++retail.count; ++retail.reachable;
            for(const auto &p:shop.scene.props)
                for(double v:{p.box.center.x,p.box.center.y,p.box.center.z,p.box.yaw})
                    mix(retail.digest,std::bit_cast<std::uint64_t>(v));
        }
        homes.report(dit::effort_names[i],"residential");
        retail.report(dit::effort_names[i],"retail");
    }
} catch(const std::exception &e) {
    std::cerr<<"ai_effort: "<<e.what()<<'\n'; return 1;
}
