#include "game/highrise/motion.hpp"
#include "engine/hillside/housing_plan.hpp"
#include "tests/mixed_validation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
using namespace omg::highrise;
using Intent = omg::city::home::Intent;
constexpr double dt = 1. / 60.;
void require(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}
bool inside(const Room &r, Point p) {
    return std::abs(p.x - r.center.x) < r.half.x &&
           std::abs(p.y - r.center.y) < r.half.y &&
           std::abs(p.z + .1 - r.center.z) < r.half.z;
}
struct Replay {
    Motion m;
    Point prev;
    double head = std::numeric_limits<double>::infinity();
    explicit Replay(const Scene &s) : m(s), prev(m.feet()) {
        require(prev.y < s.entry.y && m.standing(), "initial pose not supported on the street");
    }
    void verify(const Motion &p) {
        const auto next = p.feet();
        require(p.standing(), "replay lost support or collided with solid");
        require(std::hypot(next.x-prev.x, next.y-prev.y)<=1.82*dt+1e-6 &&
                std::abs(next.z - prev.z)<.215, "non-walking displacement during replay");
        prev = next;
        head = std::min(head, p.headroom());
    }
};
void shops(const Scene &s) {
    require(s.retail.size()==2, "missing independent shops");
    for (const auto &r : s.retail) {
        Replay p(s);
        require(r.portal != 0, "shop shares main entrance");
        const auto &room = s.rooms.at(r.room);
        const auto ok = p.m.travel(r.convenience ? "store" : "cafe", [&](const Motion &m) {
            p.verify(m);
            require(!m.open(0), "retail access opened the residential entrance");
            for (const auto &other : s.retail) {
                if (other.portal != r.portal)
                    require(!inside(s.rooms.at(other.room), m.feet()) && !m.open(other.portal),
                            "a shop route entered the other shop");
            }
        });
        require(ok && p.m.floor()==0 && p.m.open(r.portal)==1. && inside(room, p.m.feet()),
                "shop is not independently reachable from the street");
    }
}
void guestAccess(const Scene &s) {
    Motion rejected(s,false);
    require(!rejected.travel("all") && !rejected.open(0) &&
            rejected.feet().y<s.entry.y, "guest bypassed the residence lock");
    for (const auto &r : s.retail) {
        Motion customer(s,false);
        require(customer.travel(r.convenience ? "store" : "cafe") &&
                customer.open(r.portal)==1. && !customer.open(0),
                "residence credential was wrongly required to shop");
    }
}

void cameraRoutes(const Scene &s) {
    for (const auto &view : {"apartment2","apartment3"}) {
        Replay p(s);
        const int f = view[9]-'1';
        require(p.m.travel(view,[&](const Motion &m) { p.verify(m); }) &&
                !p.m.stats().rides && p.m.floor()==f &&
                std::abs(p.m.eye().z-p.m.feet().z-1.60)<1e-7, "invalid residential capture pose");
        const auto unit = std::ranges::find_if(s.units,[&](const Unit &u) {
            return u.level==f && p.m.open(u.portal)==1.;
        });
        require(unit!=s.units.end() && p.m.facing().y<0., "camera not in the south-facing unit");

        if (f == 2) {
            const auto kitchen = std::ranges::find_if(unit->rooms, [&](std::uint32_t id) {
                return s.rooms.at(id).role == omg::home::KITCHEN && inside(s.rooms.at(id),p.m.feet());
            });
            require(kitchen != unit->rooms.end(), "3F capture did not enter its furnished kitchen");
            continue;
        }
        auto &m = p.m;
        const auto &door = s.portals.at(unit->portal);
        const auto tick = [&](Intent in = {}, int n = 1) {
            while(n-- > 0) { m.step(in,dt); require(m.standing(), "interaction lost player support"); }
        };
        const auto use = [&]() {
            Intent i;
            i.use = true;
            tick(i);
            tick({},60);
        };
        m.lookAt({door.center.x,door.center.y,door.center.z+1.60});
        Intent walk;
        walk.move.y=-1.;
        tick(walk,18);
        use();
        require(m.open(unit->portal)==0., "unit door did not latch");
        walk.move.y=1.;
        tick(walk,19);
        Intent bolt;
        bolt.bolt=true;
        tick(bolt);
        use();
        require(m.locked(unit->portal) && m.open(unit->portal)==0., "E defeated the unit bolt");
        Intent viewer;
        viewer.lookThrough=true;
        const auto before=m.feet();
        tick(viewer);
        require(m.peeking() && m.feet().x==before.x && m.feet().y==before.y &&
                m.facing().y*door.inward.y<-.99, "peephole invalid");
        tick();
        tick(bolt);
        require(!m.peeking() && !m.locked(unit->portal), "bolt/viewer failed to release");
    }
}

void residence(const Scene &s) {
    Replay p(s);
    std::array<bool,6> landings{};
    require(p.m.travel("all", [&](const Motion &m) {
        p.verify(m);
        for (const auto &r : s.retail) {
            require(!inside(s.rooms.at(r.room), m.feet()) && !m.open(r.portal),
                    "residential access went through a storefront");
        }
        const auto f = m.floor();
        if (std::abs(m.feet().z - altitude(s,f) - height(s,f)*.5)<1e-7)
            landings.at(f) = true;
    }), "could not walk from street via residence to all flats and back");
    const auto count = unsigned(18*(s.floors-1));
    const auto &m = p.m.stats();
    require(!m.rides && m.visited == s.units.size() && m.climbed==count && m.descended==count &&
            p.m.floor()==0 && p.m.feet().y<s.entry.y &&
            std::all_of(landings.begin(),landings.begin()+s.floors-1,[](bool a){return a;}) &&
            p.head>=2.05, "stair count, clearance or destination mismatch");
    for (const auto &unit : s.units)
        require(p.m.open(unit.portal)==1., "apartment door was not opened");
    Motion e(s);
    require(e.travel("elevator") && e.stats().rides == 1 && e.floor()==1, "1F elevator did not reach 2F");
    Intent ride;
    ride.use = true;
    for(int i=2;i<=s.floors;++i) {
        const auto button = s.cores.at(e.floor()).lifts[1];
        e.lookAt({button.x + .82, button.y - .046, button.z + 1.15});
        e.step(ride, dt);
        require(e.standing() && e.floor()==i%s.floors && e.stats().rides==unsigned(i),
                "elevator skipped or could not reach floor");
        require(std::abs(e.feet().z-altitude(s,e.floor()))<1e-6, "elevator missed slab");
    }
    std::cout << "seed=" << s.seed << " floors=" << s.floors << " shops=2 units=" << m.visited
              << " up/down=" << m.climbed << '/' << m.descended << " ticks=" << m.ticks
              << " headroom=" << p.head << " elevator=" << e.stats().rides << '\n';
}
}
int main(int argc,char **argv) try {
    require(argc>=2 && argc<=5,"usage: mixed_motion assets [count=1] [start=4] [floors=5]");
    const auto count = argc>2 ? std::stoul(argv[2]) : 1ul;
    const auto start = argc>3 ? std::stoull(argv[3]) : 4ull;
    const auto floors = argc>4 ? std::stoi(argv[4]) : 5;
    require(count>0 && floors==5,"invalid count or floor count");
    for (auto i=0ul;i<count;++i) {
        try {
            const auto s = generate(Mode::Apartment,floors,start+i,argv[1],{},true);
            validateMixed(s); shops(s); residence(s);
            if (s.seed==4) { cameraRoutes(s); guestAccess(s); }
        } catch(const std::exception &e) {
            throw std::runtime_error("seed " + std::to_string(start+i) + ": " + e.what());
        }
    }
    std::cout << "PASS mixed use buildings=" << count << '\n';
    return 0;
} catch(const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
