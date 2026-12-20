#pragma once
#include "game/runtime/environment_view.hpp"
#include "game/runtime/civilization_session.hpp"
#include "engine/core/frame_clock.hpp"
#include "engine/persistence/planet_state.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/frame.hpp"
#include "engine/rhi/device.hpp"
#include "engine/scene/scene.hpp"
#include "engine/streaming/tiles.hpp"
#include "game/runtime/runtime.hpp"
#include "game/runtime/planet_surface.hpp"
#include "game/runtime/highway_stream.hpp"
#include "game/runtime/walkable_view.hpp"
#include <fstream>
namespace omg::planet {
class Session {
  public:
    Session(const RuntimeConfig &, ResourceManager &, Scene &, TaskSystem &);
    void update(Frame &, Scene &, const Window &, const FrameTiming &, unsigned);
    void submitted(const RenderStats &, const Frame &, unsigned, double);
    bool ready() const { return ready_; }
    void finish();

  private:
    enum class Mode { OrbitFlight, GroundedDistrict };
    struct Landing {
        bool creator;
        std::optional<FlightPose> arrival;
    };
    const RuntimeConfig &config_;
    Mode mode_{Mode::OrbitFlight};
    double lift_{}, districtGlow_{};
    bool departing_{};
    std::optional<Landing> landing_;
    std::optional<settlement::walkable::View> district_;
    std::optional<settlement::walkable::PlanetAnchor> anchor_;
    std::optional<city::Id> districtLayout_, unsuitable_;
    std::vector<glm::uvec4> climate_;
    void syncPlayer(double altitude);
    bool land(Frame &, const city::Lease &, unsigned);
    void takeoff(Frame &, unsigned);
    void updateDistrict(Frame &, Scene &, const Window &, const FrameTiming &, unsigned);
    std::optional<city::CivilizationSession> civilization_;
    Definition def_;
    TaskSystem &jobs_;
    std::shared_ptr<const HighwayAtlas> atlas_;
    std::optional<HighwayStream> roads_;
    std::optional<HighwayView> highwayCamera_;
    std::optional<glm::dvec3> departure_;
    std::uint64_t roadEpoch_{};
    void surveyRoads(std::span<const Portal>, std::string);
    TileStream stream_;
    std::unique_ptr<PlanetSurface> surface_;
    std::optional<env::EnvironmentView> environment_;
    Expedition state_;
    std::optional<WorldSave> slot_;
    bool resuming_{}, surfaceThird_{};
    bool prepareDistrict(const city::Lease&);
    Entity camera_, player_;
    Lease footing_;
    std::optional<Tile> previous_;
    std::optional<double> desiredHeight_;
    std::ofstream stats_, tiles_, events_;
    std::map<Patch, std::string> lastState_;
    std::vector<Request> target_;
    bool ready_{}, debug_{}, presented_{}, globePresented_{};
    double walked_{}, pitch_{}, speed_{};
    uint64_t loggedEpoch_{};
    unsigned terrainVisible_{};
    env::NatureCounts natureVisible_{};
    glm::dvec3 east_;
    void navigate(const Window &, const FrameTiming &, unsigned);
    void draw(Frame &, glm::dvec3 eye, glm::dvec3 forward);
};
} // namespace omg::planet
