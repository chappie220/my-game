#pragma once
#include "engine/persistence/world_save.hpp"
#include "game/runtime/home_scene.hpp"
#include "game/runtime/verge.hpp"
#include "game/runtime/street_views.hpp"
#include "game/settlement/planet_roam.hpp"
#include "game/settlement/walkable_props.hpp"
#include "game/runtime/planet_interchange.hpp"
#include "engine/settlement/roads.hpp"
#include <span>

namespace omg::settlement::walkable {
// Only the draws appended by a resident parcel in the landed district.
void bindPlanetFurniture(std::span<Draw> batches);

struct OutboundTrip {
    city::Route streets; // indices in the resident graded graph
    std::vector<city::HighwayStation> alignment; // junction to neighbouring town
};

// One survey lease and one graded presentation shared by both lenses.
// Neighborhood owns motion near surveyed entrances, Walker elsewhere.
class PlanetCity {
    const XiangzhouSite& site_;
    city::Lease source_;
    std::shared_ptr<city::Snapshot> graded_;
    std::shared_ptr<Mesh> ground_, paths_, farms_;
    city::Planting plants_;
    std::optional<city::Verge> verge_;
    std::map<city::Id,Geometry> buildings_;
    std::optional<city::home::Neighborhood> homes_;
    city::home::HomeScene scene_;
    glm::dmat3 axes_;
    glm::mat4 local_;
    std::vector<HighwayPortal> portals_;
    std::shared_ptr<const Mesh> highways_;
    bool visiting_{};
    unsigned floor() const;
public:
    PlanetRoam roam;
    const city::Id place;
    PlanetCity(const XiangzhouSite&,city::Lease,city::Id,std::uint64_t seed,
               std::vector<StreetProp> &props,
               std::function<bool(Point)> streetClear);
    const city::Snapshot& weatherSurvey() const { return *graded_; }
    const glm::mat4& weatherTransform() const { return local_; }
    void attachHighways(const planet::Definition&,const city::ContinentalNetwork&);
    std::span<const HighwayPortal> portals() const { return portals_; }
    std::optional<OutboundTrip> outbound(const city::ContinentalNetwork&, unsigned streetNode,
                                         city::Id neighbour) const;
    glm::vec4 coverage() const;
    void draw(Frame&,double seconds);
    std::optional<StreetShot> visitHome(env::Outdoor,std::string_view site={});
    bool visiting() const { return visiting_; }
    Point feet() const;
    Point eye() const;
    Point facing() const;
    bool approach(Point,Point,env::Outdoor);
    void step(city::home::Intent,double dt,env::Outdoor,double seconds);
    double opening() const;
    bool leaving() const;
    void depart() { visiting_=false; }
    const city::home::Plan &floorPlan(city::Id id) { return homes_->residence(id).plan; }
    const auto& homes() const { return *homes_; }
    const env::Room* room();
    void capture(planet::DistrictState&) const;
    void restore(const planet::DistrictState&,env::Outdoor);
};
}
