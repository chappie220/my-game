#include "game/xiangzhou/profile.hpp"
#include "game/character/creator.hpp"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <unistd.h>
int main() {
    namespace fs=std::filesystem;
    using namespace omg;
    auto name=(fs::temp_directory_path()/"xiangzhou-profile-XXXXXX").string();
    if(!mkdtemp(name.data())) return 1;
    struct Cleanup { fs::path path; ~Cleanup(){std::error_code ec;fs::remove_all(path,ec);} } dir{name};
    const auto path=dir.path/"slot.home";
    xiangzhou::ProfileSlot session(path,4), stale(path,4);
    xiangzhou::Profile p{character::randomize(1987).values,{1,{1,2,4}},true};
    static_assert(std::tuple_size_v<decltype(p.appearance)> == 22);
    if(session.load(p)!=p) return 7;
    session.save(p);
    if(session.load()!=p) return 8;
    std::string header;
    std::ifstream(path)>>header;
    if(header!="OMG-XIANGZHOU-2") return 9;
    if(xiangzhou::ProfileSlot(path,4).load()!=p) return 2;
    const auto rejects=[](auto f){try{f();}catch(const std::runtime_error&){return true;}return false;};
    if(!rejects([&]{stale.save(p);})||!rejects([&]{(void)xiangzhou::ProfileSlot(path,5);})) return 3;
    fs::create_symlink(path,dir.path/"linked.home");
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
    std::ofstream(path)<<"OMG-XIANGZHOU-1 4 true 1 2 2 4 0 0 0 0 0 0 0 0 0 0 0 0\n";
    if(!rejects([&]{xiangzhou::ProfileSlot old(path,4);})) return 13;
    std::ofstream(path)<<"OMG-XIANGZHOU-2 4 true 1 2 2 4 0 0\n";
    if(!rejects([&]{xiangzhou::ProfileSlot truncated(path,4);})) return 14;
}
