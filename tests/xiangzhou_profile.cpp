#include "game/xiangzhou/profile.hpp"
#include "game/character/creator.hpp"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include "save_link.hpp"
int main() {
    namespace fs=std::filesystem;
    using namespace omg;
    auto name=(fs::temp_directory_path()/"xiangzhou-profile-XXXXXX").string();
#ifdef _WIN32
    if(_mktemp_s(name.data(),name.size()+1) || !fs::create_directory(name)) return 1;
#else
    if(!mkdtemp(name.data())) return 1;
#endif
    struct Cleanup { fs::path path; ~Cleanup(){std::error_code ec;fs::remove_all(path,ec);} } dir{name};
    const auto path=dir.path/"slot.home";
    xiangzhou::ProfileSlot session(path,4), stale(path,4);
    xiangzhou::Profile p{character::randomize(1987).values,{1,{1,2,4}},true};
    static_assert(std::tuple_size_v<decltype(p.appearance)> == 24);
    p.appearance[unsigned(character::Field::gender)]=-10;
    p.appearance[unsigned(character::Field::age)]=7;
    if(session.load(p)!=p) return 7;
    session.save(p);
    if(session.load()!=p) return 8;
    std::string header;
    std::ifstream(path)>>header;
    if(header!="OMG-XIANGZHOU-3") return 9;
    if(xiangzhou::ProfileSlot(path,4).load()!=p) return 2;
    const auto rejects=[](auto f){try{f();}catch(const std::runtime_error&){return true;}return false;};
    if(!rejects([&]{stale.save(p);})||!rejects([&]{(void)xiangzhou::ProfileSlot(path,5);})) return 3;
    makeLink(path,dir.path/"linked.home");
    if(!rejects([&]{(void)xiangzhou::ProfileSlot(dir.path/"linked.home",4);})) return 4;
    auto second=p;second.quests.steps[0]=2;
    session.save(second);
    if(xiangzhou::ProfileSlot(path,4).load()!=second) return 5;
    if(session.load()!=second) return 10;
    for(unsigned i=0;i<second.appearance.size();++i){
        auto invalid=second;
        invalid.appearance[i]=character::maximum(static_cast<character::Field>(i))+1;
        if(!rejects([&]{session.save(invalid);}) || session.load()!=second) return 11;
    }
    if(xiangzhou::ProfileSlot(path,4).load()!=second) return 12;
    std::ofstream(path,std::ios::app)<<"trailing corruption";
    if(!rejects([&]{(void)xiangzhou::ProfileSlot(path,4);})) return 6;
    std::ofstream(path,std::ios::binary)<<"OMG-XIANGZHOU-1 4 true 1 2 2 4 0 0 0 0 0 0 0 0 0 0 0 0\n";
    if(!rejects([&]{xiangzhou::ProfileSlot old(path,4);})) return 13;
    std::ofstream(path,std::ios::binary)<<"OMG-XIANGZHOU-2 4 true 1 2 2 4 0 0\n";
    if(!rejects([&]{xiangzhou::ProfileSlot truncated(path,4);})) return 14;
    // A canonical 22-field slot from the previous format, including the original checksum.
    const std::string legacy="OMG-XIANGZHOU-2 4 true 1 2 2 4 "
        "-1 2 -3 4 -5 6 -7 3 -9 10 -1 2 -3 4 5 2 7 8 -9 10 3 4\n14528059625816804902\n";
    std::ofstream(path,std::ios::binary)<<legacy;
    xiangzhou::ProfileSlot upgrade(path,4), oldSession(path,4);
    const xiangzhou::Profile migrated{{-1,2,-3,4,-5,6,-7,3,-9,10,-1,2,-3,4,5,2,7,8,-9,10,3,4,0,0},
                                       {1,{2,2,4}},true};
    if(upgrade.load(p)!=migrated) return 15;
    std::ifstream(path)>>header;
    if(header!="OMG-XIANGZHOU-2") return 16;
    upgrade.save(migrated);
    std::ifstream(path)>>header;
    if(header!="OMG-XIANGZHOU-3" || xiangzhou::ProfileSlot(path,4).load()!=migrated) return 17;
    if(!rejects([&]{oldSession.save(p);})) return 18;
    std::ofstream(path,std::ios::binary)<<legacy.substr(0,legacy.size()-4)<<"000\n";
    if(!rejects([&]{xiangzhou::ProfileSlot badChecksum(path,4);})) return 19;
    auto incomplete=legacy;
    incomplete[incomplete.find('2')]='3';
    std::ofstream(path,std::ios::binary)<<incomplete;
    if(!rejects([&]{xiangzhou::ProfileSlot missingFields(path,4);})) return 20;
}
