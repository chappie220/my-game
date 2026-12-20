#pragma once
#include "engine/planet/types.hpp"

namespace omg::planet {
// Same field as Surface, without material evaluation or the normal stencil.
// The planning job supplies a prepared world and unit directions.
struct RoadSample {
    double height;
    float water, incision;
    bool ocean() const { return height == 0. || water >= .5f; }
    bool channel() const { return incision > .94; }
};
RoadSample roadSample(const Definition &, glm::dvec3 up);
} // namespace omg::planet
