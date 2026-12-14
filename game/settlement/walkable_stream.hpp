#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace omg::settlement::walkable {
struct Footprint {
    std::uint64_t id{};
    double x{},y{},halfX{},halfY{},yaw{};
};
struct StreamMetrics {
    std::size_t loads{},unloads{},resident{},peak{};
};
class Stream {
    struct Entry { Footprint box; std::uint64_t recent{}; bool active{}; };
    std::vector<Entry> entries_;
    std::size_t capacity_;
    std::uint64_t tick_{};
    StreamMetrics metrics_{};
public:
    static constexpr double activateDistance=35., deactivateDistance=50.;
    explicit Stream(std::vector<Footprint> footprints,std::size_t capacity=5)
        : capacity_(capacity) {
        if (capacity_==0 || capacity_>6) throw std::invalid_argument("invalid interior capacity");
        std::ranges::sort(footprints,{},&Footprint::id);
        entries_.reserve(footprints.size());
        for(auto b:footprints) {
            if(!(b.halfX>0 && b.halfY>0 && std::isfinite(b.halfX) && std::isfinite(b.halfY) &&
                std::isfinite(b.yaw) && std::isfinite(b.x) && std::isfinite(b.y)) ||
                (!entries_.empty() && entries_.back().box.id==b.id))
                throw std::invalid_argument("invalid building footprint");
            entries_.push_back({b});
        }
    }
    static double distanceSquared(const Footprint &b,double x,double y) {
        const double c=std::cos(b.yaw),s=std::sin(b.yaw),u=x-b.x,v=y-b.y;
        const double a=std::max(0., std::abs(c*u+s*v)-b.halfX);
        const double d=std::max(0., std::abs(-s*u+c*v)-b.halfY);
        return a*a+d*d;
    }
    bool active(std::uint64_t id) const {
        const auto it=std::ranges::lower_bound(entries_,id,{},[](const Entry &e){return e.box.id;});
        return it!=entries_.end() && it->box.id==id && it->active;
    }
    const StreamMetrics &metrics() const {return metrics_;}
    // External payloads must stay keyed by ID and survive while active().
    // load commits its resources atomically on success; unload must not throw.
    template<class Load,class Unload>
    void update(double x,double y,std::optional<std::uint64_t> occupied,
                Load &&load,Unload &&unload,std::size_t activationBudget=1) {
        ++tick_;
        const auto distance=[&](const Entry &e){return distanceSquared(e.box,x,y);};
        const auto pinned=[&](const Entry &e){return occupied==e.box.id;};
        const auto evict=[&](Entry &e){
            unload(e.box.id); e.active=false; --metrics_.resident; ++metrics_.unloads;
        };
        for(auto &e:entries_) if(e.active && !pinned(e) && distance(e)>=deactivateDistance*deactivateDistance) evict(e);
        Entry *near=nullptr;
        for(auto &e:entries_)
            if(!near || std::tuple(!pinned(e),distance(e),e.box.id) < std::tuple(!pinned(*near),distance(*near),near->box.id))
                near=&e;
        if(near && near->active && (pinned(*near)||distance(*near)<=activateDistance*activateDistance)) near->recent=tick_;
        while(activationBudget--!=0) {
            Entry *candidate=nullptr,*victim=nullptr;
            for(auto &e:entries_) {
                if(!e.active && (pinned(e)||distance(e)<=activateDistance*activateDistance) &&
                    (!candidate || std::tuple(!pinned(e),distance(e),e.box.id)<
                                   std::tuple(!pinned(*candidate),distance(*candidate),candidate->box.id))) {
                    candidate=&e;
                }
            }
            if(!candidate) break;
            if(metrics_.resident==capacity_) {
                // A stationary cluster must not churn its cache by loading
                // successively farther neighbors. Keep the existing resident
                // on a distance tie; among replaceable entries honor LRU.
                for(auto &e:entries_) if(e.active && !pinned(e) &&
                    (pinned(*candidate)||distance(e)>distance(*candidate)) &&
                    (!victim || std::tuple(e.recent,-distance(e),e.box.id)<
                                std::tuple(victim->recent,-distance(*victim),victim->box.id))) victim=&e;
                if(!victim) break;
            }
            if constexpr (std::is_same_v<decltype(load(candidate->box.id)),bool>) {
                // Async clients publish only after collision+draw payloads
                // are ready. While pending, retain the old resident set.
                if (!load(candidate->box.id)) break;
            } else {
                load(candidate->box.id);
            }
            if(victim) evict(*victim);
            candidate->recent=tick_;
            candidate->active=true;
            ++metrics_.resident; ++metrics_.loads;
            metrics_.peak=std::max(metrics_.peak,metrics_.resident);
        }
    }
};
}
