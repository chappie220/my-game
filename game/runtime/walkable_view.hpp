#pragma once

#include "engine/core/frame_clock.hpp"
#include "engine/environment/weather_evolution.hpp"
#include "engine/persistence/world_save.hpp"
#include "engine/settlement/stream.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/frame.hpp"
#include "game/runtime/runtime.hpp"
#include "game/settlement/xiangzhou_site.hpp"
#include <memory>
#include <span>

namespace omg::city { struct ContinentalNetwork; }
namespace omg::settlement::walkable {
struct HighwayPortal;
struct PlanetLight {
    glm::vec3 sunDirection, sunColor;
    float intensity;
    glm::vec4 sky, fog; // sky.xyz is local up, sky.w is cloud cover
    glm::vec3 clear;
    Atmosphere atmosphere;
    env::WeatherSnapshot weather;
    env::Outdoor outside;
    std::span<const glm::uvec4> climate; // packed corners in active tile order
    env::WeatherTrend trend{};
    env::WeatherTransport transport{};
};

class View {
public:
    explicit View(const RuntimeConfig&);
    View(const RuntimeConfig&,XiangzhouSite,PlanetAnchor,city::Lease,city::Id place,
         const planet::Definition&,const city::ContinentalNetwork&);
    void capture(planet::WorldSave&) const;
    void restore(const planet::WorldSave&,env::Outdoor);
    const city::Snapshot &pavementSurvey() const;
    std::span<const HighwayPortal> portals() const;
    bool canExitOnFoot() const;
    void drawFlight(Frame&,glm::dvec3 eye);
    ~View();
    View(const View&)=delete;
    View& operator=(const View&)=delete;
    void update(Frame&,const Window&,const FrameTiming&,float aspect,unsigned frameIndex);
    void updateInPlanet(Frame&,const Window&,const FrameTiming&,float aspect,unsigned frameIndex,
                        const PlanetLight&,std::span<const planet::Lease>,const planet::Definition&);
    glm::dvec3 playerPlanetPosition() const;
    double playerPlanetHeading() const;
    void landFromPlanet(glm::dvec3,double);
    bool wantsTakeoff();
    void setFlightBlend(float amount);
    bool inCreator() const;
    void setCreator(bool);
    void leaveDistrict();
    void finish();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
