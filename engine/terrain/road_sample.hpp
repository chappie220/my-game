#pragma once
#include "engine/planet/types.hpp"

namespace omg::planet {
// Same field as Surface, without material evaluation or the normal stencil.
// The planning job supplies a prepared world and unit directions.
struct RoadSample {
    double height;
    float water, incision;
};
RoadSample roadSample(const Definition &, glm::dvec3 up);
} // namespace omg::planet
