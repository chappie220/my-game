#pragma once
#include "game/vehicles/vehicle_asset.hpp"
#include "game/vehicles/vehicle_camera.hpp"
#include "engine/renderer/frame.hpp"
#include "game/character/model.hpp"

namespace omg::vehicles {
enum class GearDisplay { Park, Reverse, Neutral, Drive, Numbered };
struct VehicleDashboardData {
    float kmh, rpm, powerKW, throttlePercent, brakePercent, waterDepth;
    int gear;
    GearDisplay range;
    bool abs, tcs, handbrake, overturned, righting;
    physics::vehicle::EngineFault fault;
    VehicleCameraMode mode;
    std::array<float, unsigned(Lamp::count)> lamps;
};
// Prepared on profile change. Character bind meshes use +Y forward.
// The seated palette is reusable across frames and vehicles.
struct SeatedDriver {
    explicit SeatedDriver(character::Model &, const character::Profile &);
    std::array<glm::mat4, 45> joints;
    glm::mat4 hipFromModel;
};
class VehiclePresentation {
  public:
    explicit VehiclePresentation(std::shared_ptr<const VehicleAsset>);
    // Replace at a frame barrier. Existing frames keep their mesh leases.
    void reload(const std::filesystem::path &);
    void paint(glm::vec3 linearColor);
    const VehicleAsset &asset() const { return *asset_; }
    void update(const physics::vehicle::VehicleSnapshot &previous,
                const physics::vehicle::VehicleSnapshot &current, double alpha, glm::dvec3 renderOrigin,
                VehicleCameraMode);
    const physics::vehicle::VehicleSnapshot &sample() const { return pose_; }
    const VehicleDashboardData &dashboard() const { return dash_; }
    std::span<const Draw> draws() const { return draws_; }
    std::span<const glm::mat4> matrices() const { return transforms_; }
    std::optional<glm::mat4> driver(const SeatedDriver &) const;

  private:
    std::shared_ptr<const VehicleAsset> asset_;
    std::optional<glm::vec3> paint_;
    std::vector<glm::mat4> transforms_;
    std::vector<Draw> draws_;
    physics::vehicle::VehicleSnapshot pose_{};
    VehicleDashboardData dash_{};
};
} // namespace omg::vehicles
