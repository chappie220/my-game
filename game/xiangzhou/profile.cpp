#include "game/xiangzhou/profile.hpp"
#include <array>
#include <cerrno>
#include <fstream>
#include <format>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <string_view>
#include <utility>

#ifdef _WIN32
#include "engine/persistence/windows_files.hpp"
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace omg::xiangzhou {
namespace {
#ifndef _WIN32
struct File {
    int fd;
    ~File(){ if(fd>=0) close(fd); }
};
#endif
[[noreturn]] void problem(const char* what) { throw std::runtime_error(what); }
std::string read(const std::filesystem::path& path) {
    const auto s=std::filesystem::symlink_status(path);
    if(!std::filesystem::exists(s)) return {};
    if(!std::filesystem::is_regular_file(s) || std::filesystem::file_size(path)==0 ||
       std::filesystem::file_size(path)>1024) problem("not an OMG Xiangzhou profile");
    std::ifstream stream(path,std::ios::binary);
    if(!stream) problem("cannot read Xiangzhou profile");
    std::array<char,1025> bytes{};
    stream.read(bytes.data(),bytes.size());
    if(stream.bad() || stream.gcount()==0 || stream.gcount()>1024) problem("invalid Xiangzhou profile length");
    return {bytes.data(),std::size_t(stream.gcount())};
}
std::uint64_t hash(std::string_view bytes) {
    std::uint64_t h=14695981039346656037ULL;
    for(unsigned char c:bytes) h=(h^c)*1099511628211ULL;
    return h;
}
struct Format {
    std::string_view magic;
    std::size_t sliders;
};
constexpr Format v2{"OMG-XIANGZHOU-2",22},v3{"OMG-XIANGZHOU-3",24};
static_assert(static_cast<unsigned>(character::Field::gender)==v2.sliders);
static_assert(static_cast<unsigned>(character::Field::count)==v3.sliders);
std::string encode(const Profile& p,std::uint64_t key,Format format) {
    quests::QuestManager test;
    if(!test.restore(p.quests)) problem("invalid quest progression");
    std::string body=std::format("{} {} {} {}",format.magic,key,p.thirdPerson,unsigned(p.quests.active));
    for(auto n:p.quests.steps) body+=std::format(" {}",unsigned(n));
    if(!character::valid(character::Profile{p.appearance})) problem("invalid character profile");
    for(std::size_t i=0;i<format.sliders;++i) body+=std::format(" {}",p.appearance[i]);
    return std::format("{}\n{}\n",body,hash(body));
}
Profile decode(const std::string& bytes,std::uint64_t key) {
    std::istringstream in(bytes);
    in.imbue(std::locale::classic());
    Profile p;
    std::string magic,mode;
    std::uint64_t seed;
    unsigned active;
    if(!(in>>magic>>seed>>mode>>active) || (magic!=v2.magic && magic!=v3.magic) || seed!=key
       || (mode!="true" && mode!="false") || active>2)
        problem("incompatible Xiangzhou profile");
    p.thirdPerson=mode=="true";
    p.quests.active=static_cast<std::uint8_t>(active);
    for(auto& step:p.quests.steps) {
        unsigned value;
        if(!(in>>value) || value>4) problem("invalid quest step");
        step=static_cast<std::uint8_t>(value);
    }
    // Verify the original encoding before migrating. The new sliders default to zero in memory.
    const auto format=magic==v2.magic?v2:v3;
    for(std::size_t i=0;i<format.sliders;++i)
        if(!(in>>p.appearance[i])) problem("missing character slider");
    if(encode(p,key,format)!=bytes) problem("Xiangzhou profile checksum mismatch");
    return p;
}
}
ProfileSlot::ProfileSlot(std::filesystem::path path,std::uint64_t seed):path_(std::move(path)),key_(seed) {
    if(!path_.empty()) revision_=read(path_);
    if(!revision_.empty()) cached_=decode(revision_,key_);
}
Profile ProfileSlot::load(Profile fallback) const {return cached_.value_or(fallback);}
void ProfileSlot::save(const Profile& p) {
    if(path_.empty()) return;
    auto bytes=encode(p,key_,v3);
    if(bytes==revision_) return;
#ifdef _WIN32
    const winfile::DirectoryLock directory(path_);
    if(read(path_)!=revision_) problem("Xiangzhou profile changed in another session");
    winfile::publish(path_,bytes);
    revision_=std::move(bytes);
    cached_=p;
#else
    const auto parent=path_.has_parent_path()?path_.parent_path():std::filesystem::path(".");
    const File directory{open(parent.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC)};
    if(directory.fd<0 || flock(directory.fd,LOCK_EX)) problem("Xiangzhou profile directory unavailable");
    if(read(path_)!=revision_) problem("Xiangzhou profile changed in another session");
    auto name=(parent/(path_.filename().string()+".tmp.XXXXXX")).string();
    const File temp{mkstemp(name.data())};
    if(temp.fd<0) problem("cannot stage Xiangzhou profile");
    try {
        std::string_view remaining(bytes);
        while(!remaining.empty()) {
            const auto n=write(temp.fd,remaining.data(),remaining.size());
            if(n<0 && errno==EINTR) continue;
            if(n<=0) problem("cannot write Xiangzhou profile");
            remaining.remove_prefix(std::size_t(n));
        }
        if(fsync(temp.fd) || rename(name.c_str(),path_.c_str())) problem("cannot publish Xiangzhou profile");
        revision_=std::move(bytes);
        cached_=p;
        if(fsync(directory.fd)) problem("cannot sync Xiangzhou profile directory");
    } catch(...) { unlink(name.c_str()); throw; }
#endif
}
}
