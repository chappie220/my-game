#include "tests/highrise_validation.hpp"
#include <iostream>

int main(int argc,char **argv) try {
    using namespace omg::highrise;
    if(argc<2 || argc>4) throw std::invalid_argument("assets [count [first_seed]]");
    for(int floors:{3,7}) {
        bool rejected=false;
        try { generate(Mode::Office,floors,1,argv[1]); }
        catch(const std::invalid_argument &) { rejected=true; }
        validation::check(rejected,"unsupported storey count");
    }
    const int count=argc>2?std::stoi(argv[2]):1;
    const auto start=argc>3?std::stoull(argv[3]):count==1?4ULL:0ULL;
    validation::check(count>0,"empty geometry sweep");
    for(int i=0;i<count;++i) for(auto mode:{Mode::Office,Mode::Apartment}) {
        auto seed=start+static_cast<std::uint64_t>(i);
        const auto s=generate(mode,4+seed%3,seed,argv[1]);
        validate(s);
        const auto frames=std::ranges::count_if(s.props,[](const auto &p){return wall_socket::framedArt(p.asset);});
        validation::check(mode==Mode::Apartment ? frames>0 : frames==0,"wall decor appeared in wrong mode");
        if(!i && mode==Mode::Apartment) {
            auto damaged=s;
            auto frame=std::ranges::find_if(damaged.props,[](const auto &p){return wall_socket::framedArt(p.asset);});
            const auto p=std::ranges::find_if(damaged.portals,[&](const auto &d){return d.level==frame->level;});
            frame->box.center.x=p->center.x;
            frame->box.center.y=p->center.y;
            try {
                validation::geometry(damaged);
                throw std::logic_error("unbacked wall art negative control missed");
            } catch(const std::runtime_error &) {}
        }
        if(!i && mode==Mode::Office) {
            auto expectRejected=[](const Scene &changed) {
                try { validate(changed); }
                catch(const std::runtime_error &) { return; }
                throw std::logic_error("geometry negative control missed");
            };
            auto damaged=s;
            damaged.cores.at(2).stair.x+=.01;
            expectRejected(damaged);
            damaged=s;
            damaged.props.push_back(damaged.props.front());
            expectRejected(damaged);
            damaged=s;
            auto cabinet=std::ranges::find(damaged.props,"bookcase",&Prop::asset);
            validation::check(cabinet!=damaged.props.end(),"missing negative-control cabinet");
            cabinet->box.center.y=10.10; // next to glazing without intersecting the pane itself
            try {
                validation::curtainFurniture(damaged);
                throw std::logic_error("curtain negative control missed");
            } catch(const std::runtime_error &e) {
                validation::check(std::string_view(e.what())=="blocked curtain: bookcase",
                                  "curtain negative control failed for the wrong reason");
            }
            damaged=s;
            auto &q=damaged.shell.front();
            q.center=damaged.shell.at(1).center;
            expectRejected(damaged);
        }
        std::cout<<"seed="<<seed<<" mode="<<(mode==Mode::Office?"office":"apartment")
                 <<" storeys="<<s.floors<<" units="<<s.units.size()<<" props="<<s.props.size()
                 <<" wall_frames="<<frames<<" shell="<<s.shell.size()<<" calls="<<s.callsA<<"/"<<s.callsB<<"/"<<s.callsCommercial
                 <<" blocked_curtain=0 solid_shell_overlap=0 solid_prop_overlap=0 solid_prop_shell_overlap=0 core_delta=0"<<std::endl;
    }
} catch(const std::exception &e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
