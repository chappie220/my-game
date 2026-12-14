#pragma once
#include "game/hillside/scene.hpp"
#include <type_traits>

namespace omg::settlement::walkable {
// Serialize numeric fields, not C++ struct padding/pointers. Comparison uses
// the full byte strings, not a digest, and includes posed collision geometry.
struct Snapshot {
    std::vector<char> bytes;
    template<class T> requires std::is_arithmetic_v<T>
    void put(T v) {
        const auto *p=reinterpret_cast<const char*>(&v);
        bytes.insert(bytes.end(),p,p+sizeof(T));
    }
    void put(const std::string &s) { put(s.size()); bytes.insert(bytes.end(),s.begin(),s.end()); }
    void put(hillside::Point p) {put(p.x);put(p.y);put(p.z);}
    void put(const hillside::Box &b) {
        put(b.center);put(b.half);put(b.yaw);put(b.pitch);put(b.material);put(b.solid);put(b.walkable);
    }
    template<class S> void scene(const S &s) {
        put(s.seed);put(s.entry);
        put(s.rooms.size());
        for(const auto &r:s.rooms) {put(r.id);put(r.level);put(r.role);put(r.center);put(r.half);}
        put(s.props.size());
        for(const auto &p:s.props) {put(p.asset);put(p.level);put(p.room);put(p.box);}
        put(s.shell.size());
        for(const auto &b:s.shell) put(b);
        put(s.portals.size());
        for(const auto &p:s.portals) {
            put(p.center);put(p.inward);put(p.width);put(p.height);put(p.level);put(int(p.kind));
            if constexpr(requires {p.to;}) { put(p.from);put(p.to);put(p.unit); }
        }
        if constexpr(requires { s.terrain; }) {
            put(s.terrain.size());
            for(const auto &t:s.terrain) {
                for(auto p:t.p) put(p);
                for(auto n:t.normal) put(n);
                put(t.source);
            }
        } else {
            put(s.cores.size());
            for(const auto &c:s.cores) {put(c.stair);for(auto p:c.lifts) put(p);put(c.half);}
        }
    }
};
}
