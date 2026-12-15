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
    session.save(p);
    if(xiangzhou::ProfileSlot(path,4).load()!=p) return 2;
    const auto rejects=[](auto f){try{f();}catch(const std::runtime_error&){return true;}return false;};
    if(!rejects([&]{stale.save(p);})||!rejects([&]{(void)xiangzhou::ProfileSlot(path,5);})) return 3;
    fs::create_symlink(path,dir.path/"linked.home");
    if(!rejects([&]{(void)xiangzhou::ProfileSlot(dir.path/"linked.home",4);})) return 4;
    auto second=p;second.quests.steps[0]=2;
    session.save(second);
    if(xiangzhou::ProfileSlot(path,4).load()!=second) return 5;
    std::ofstream(path,std::ios::app)<<"trailing corruption";
    if(!rejects([&]{(void)xiangzhou::ProfileSlot(path,4);})) return 6;
}
