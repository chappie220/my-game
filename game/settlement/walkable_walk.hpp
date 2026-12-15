#pragma once
#include "game/settlement/walkable_plan.hpp"
#include "game/settlement/walkable_props.hpp"
#include "game/highrise/motion.hpp"
#include "game/hillside/motion.hpp"

#include <functional>
#include <optional>
#include <span>

namespace omg::planet { struct DistrictState; }

namespace omg::settlement::walkable {
struct Controllers { highrise::Motion* high{}; hillside::Motion* house{}; };
class Walker {
public:
    using Lookup=std::function<Controllers(std::uint64_t)>;
    using StepObserver=std::function<void()>;
    Walker(const Plan&,Lookup,std::span<const StreetProp> street={});
    void step(city::home::Intent,double dt);
    void capture(planet::DistrictState&) const;
    void restore(const planet::DistrictState&);
    std::span<const city::home::DoorEvent> events() const { return events_; }
    double opening() const;
    Point feet() const;
    Point eye() const;
    Point facing() const;
    bool peeking() const;
    bool inside() const;
    std::optional<std::uint64_t> owner() const;
    void lookAt(Point);
    bool moveTo(Point);
    using Support=std::function<std::optional<double>(double,double)>;
    using Obstacle=std::function<bool(Point)>;
    void outdoorGeometry(Support height,Obstacle obstacle);
    bool streetClear(Point) const;
    bool adoptOutside(Point, double yaw);
    bool leaveBuilding(const StepObserver& afterStep={});
    bool tour(std::string_view,const StepObserver& afterStep={});
    bool tourParcel(std::uint64_t id,std::string_view view={},const StepObserver& afterStep={});
private:
    const Plan& plan_;
    Lookup lookup_;
    std::span<const StreetProp> street_;
    Point outdoors_;
    Support height_;
    Obstacle obstacle_;
    double yaw_{},pitch_{};
    const Parcel* parcel_{};
    StepObserver observer_;
    std::vector<Point> returnPath_;
    std::vector<city::home::DoorEvent> events_;
    void collect(std::span<const city::home::DoorEvent>);
    void observe();
    bool propBlocks(Point) const;
    bool lotBlocks(Point) const;
    bool outsideStep(Point,double);
    bool go(const Parcel&);
    bool visit(const Parcel&,std::string_view);
    bool leave();
};
}
