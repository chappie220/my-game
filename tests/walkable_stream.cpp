#include "game/settlement/walkable_stream.hpp"

#include <array>
#include <iostream>
#include <map>
#include <memory>
#include <numbers>

using namespace omg::settlement::walkable;
void check(bool v) { if(!v) throw std::logic_error("failed stream invariant"); }
int main() {
    using Bytes=std::array<unsigned char,512>;
    std::map<std::uint64_t,std::unique_ptr<Bytes>> live;
    const auto load=[&](std::uint64_t id) {
        auto buffer=std::make_unique<Bytes>();
        for(std::size_t i=0;i<buffer->size();++i) (*buffer)[i]=static_cast<unsigned char>(id*13+i*23);
        check(live.emplace(id,std::move(buffer)).second);
    };
    const auto unload=[&](std::uint64_t id){check(live.erase(id)==1u);};
    const auto none=std::nullopt;
    Stream s({{7,0,0,4,2,0}});
    s.update(39,0,none,load,unload,0);
    check(!s.active(7) && live.empty());
    for(int i=0;i<20;++i) {
        s.update(39.00001,0,none,load,unload);
        check(live.empty());
        s.update(39,0,none,load,unload);
        check(s.active(7));
        for(std::size_t j=0;j<512;++j) check(live.at(7)->at(j)==static_cast<unsigned char>(7*13+j*23));
        s.update(53.9999,0,none,load,unload);
        check(s.active(7));
        s.update(54,0,7,load,unload);
        check(s.active(7));
        s.update(54,0,none,load,unload);
        check(!s.active(7) && live.empty());
    }
    check(s.metrics().loads==20 && s.metrics().unloads==20 && s.metrics().peak==1);
    check(Stream::distanceSquared({1,0,0,1,4,std::numbers::pi/2},-5,0)==1.);
    Stream busy({{5,-25,0,1,1,0},{2,-20,0,1,1,0},{3,-10,0,1,1,0},{1,0,0,1,1,0},
                 {4,10,0,1,1,0},{6,20,0,1,1,0},{7,25,0,1,1,0}});
    busy.update(0,0,none,load,unload);
    check(busy.active(1) && busy.metrics().resident==1);
    for(int i=0;i<20;++i) busy.update(0,0,none,load,unload);
    check(busy.metrics().peak==5 && busy.metrics().loads==5 && busy.metrics().unloads==0);
    busy.update(25,0,1,load,unload);
    check(busy.active(1)&&busy.active(7)&&busy.metrics().resident==5);
    busy.update(100,0,1,load,unload);
    check(busy.metrics().resident==1 && busy.active(1));
    busy.update(100,0,none,load,unload);
    check(busy.metrics().resident==0 && live.empty());
    Stream failure({{7,0,0,2,2,0}});
    try { failure.update(0,0,none,[](std::uint64_t){throw 42;},unload); }
    catch(int) {}
    check(failure.metrics().resident==0 && !failure.active(7));
    failure.update(0,0,none,load,unload);
    check(failure.active(7));
    failure.update(60,0,none,load,unload);
    check(live.empty());
    Stream waiting({{11,0,0,1,1,0},{12,24,0,1,1,0}},1);
    waiting.update(0,0,none,load,unload);
    waiting.update(24,0,none,[](std::uint64_t){return false;},unload);
    check(waiting.active(11) && !waiting.active(12) && live.size()==1);
    waiting.update(24,0,none,[&](std::uint64_t id){load(id);return true;},unload);
    check(!waiting.active(11) && waiting.active(12) && live.size()==1);
    waiting.update(100,0,none,load,unload);
    check(live.empty());
    std::cout<<"PASS stream: 20 restream cycles, deterministic byte replay, hysteresis, pinning, LRU cap and no payloads left\n";
}
