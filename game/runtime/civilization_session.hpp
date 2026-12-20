#pragma once
#include "engine/platform/window.hpp"
#include "engine/settlement/regional_stream.hpp"
#include "game/runtime/civilization_overlay.hpp"
#include "game/runtime/metro_world.hpp"
#include "game/runtime/runtime.hpp"
#include "game/runtime/settlement_landscape.hpp"
#include "game/runtime/settlement_pages.hpp"

namespace omg::city {
// Planet coordinates own the camera. Local mesh pages remain in surveyed
// east/north/elevation metres until submission relative to the camera.
class CivilizationSession {
public:
  CivilizationSession(const RuntimeConfig &, ResourceManager &);
  const planet::Definition &world() const { return plan_->config.world; }
  const ContinentalNetwork &highways() const { return *plan_->transport.highways; }
  auto roadLease() const { return plan_->transport.highways; }
  bool engineering(double altitude) const { return layer_==5 && altitude>=500. && altitude<5000.; }
  float pavementCoverage(double altitude) const;
  Lease activeSurvey() const;
  // Survey tangent origin (unit direction) and reserved radius in metres.
  std::vector<glm::dvec4> surveyReserves() const;
  Id districtPlace() const { return request_.value().config.settlement; }
  void resumeDistrict(Id place, bool grounded);
  const Place &primaryPlace() const;
  void requestDistrict(std::optional<glm::dvec3> resume, bool animate);
  bool update(planet::FlightPose &, const Window &, unsigned frame,
              double seconds, bool globePresented = false, bool groundControls = false);
  double elevation(glm::dvec3 up, double fallback) const {
    return metropolis_.elevation(up, fallback);
  }
  bool draw(Frame &, glm::dvec3 eye, double altitude, bool debug, std::optional<Id> replaced = {});
  bool jumped() const { return jumped_; }
  bool travelling() const { return flight_.has_value(); }
  bool coastalArrived() const { return coastalArrived_; }
  void cancelTravel();

private:
  struct Destination {
    unsigned region;
    Id place; // zero for an independent field survey
    glm::dvec3 up;
  };
  struct Resident {
    Pages pages;
    Lease local;
    std::shared_ptr<const Mesh> farm, ground;
    Planting planting;
    double warmth{};
    explicit Resident(ResourceManager &catalog) : pages(catalog) {}
  };
  ResourceManager &catalog_;
  std::shared_ptr<const GlobalPlan> plan_;
  RegionalSet stream_;
  CivilizationOverlay overlay_;
  struct RoadPage {
    planet::Tangent chart;
    std::shared_ptr<const Mesh> mesh;
  };
  std::optional<RoadPage> preview_;
  metro::WorldLayer metropolis_;
  std::vector<std::vector<Destination>> locations_;
  std::vector<Destination> tour_;
  std::map<unsigned, Resident> residents_;
  std::optional<Destination> focus_;
  std::optional<Id> districtPlace_;
  std::optional<Destination> districtVisit_;
  bool animateDistrict_{};
  std::optional<planet::Flight> flight_;
  std::optional<Request> request_;
  std::optional<unsigned> visit_;
  std::optional<unsigned> current_;
  unsigned layer_{};
  bool startAtCenter_{};
  bool touring_{}, jumped_{}, landing_{}, interactive_{};
  bool coastalReplay_{}, coastalStarted_{}, coastalArrived_{}, walkArrival_{};
  bool coastalGround(const Place&) const;
  void enterPlace(const Place&, planet::FlightPose&);
  void visit(Destination, planet::FlightPose &, bool animate = false);
  void land(planet::FlightPose &, glm::dvec3, double);
};
} // namespace omg::city
