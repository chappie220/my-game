#pragma once

#include "engine/planet/coordinates.hpp"
#include "game/settlement/walkable_plan.hpp"
#include <numbers>

namespace omg::settlement::walkable {
// The district is a rigid chart in the survey tangent plane. Yaw is measured
// counterclockwise from street +X, flight heading clockwise from survey north.
class PlanetAnchor {
public:
    PlanetAnchor(planet::Tangent survey, Point origin, Point east)
        : frame_{survey.planet({origin.x,origin.y,origin.z}),
                 survey.axes * glm::dmat3{{east.x,east.y,0.},{-east.y,east.x,0.},{0.,0.,1.}}},
          streetHeading_(std::atan2(east.x,east.y)) {}

    glm::dvec3 originPlanet() const { return frame_.origin; }
    glm::dmat3 localToPlanetBasis() const { return frame_.axes; }
    glm::dvec3 toPlanet(Point p) const { return frame_.planet({p.x,p.y,p.z}); }
    Point toLocal(glm::dvec3 p) const {
        const auto q=frame_.local(p);
        return {q.x,q.y,q.z};
    }
    double planetHeading(double yaw) const {
        return std::remainder(streetHeading_-yaw,2.*std::numbers::pi);
    }
    double localYaw(double heading) const { return planetHeading(heading); }
    glm::mat4 planetTileModel(glm::dvec3 tileOriginPlanet) const {
        glm::mat4 model{glm::transpose(frame_.axes)};
        model[3]=glm::vec4(frame_.local(tileOriginPlanet),1.);
        return model;
    }
private:
    planet::Tangent frame_;
    double streetHeading_;
};
}
