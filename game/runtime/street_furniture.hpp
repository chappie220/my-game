#pragma once

#include "engine/renderer/frame.hpp"
#include "game/settlement/walkable_props.hpp"
#include <cstddef>
#include <span>

namespace omg::city { struct Graph; struct Pavement; }
namespace omg::settlement::walkable {
class PlanetRoam;
std::vector<StreetProp> surveyedStreetProps(const Plan &,std::uint64_t seed,
        const PlanetRoam &,const city::Graph &,const city::Pavement &);
// Cut only the upper paving slabs. The caller finalizes the resulting mesh.
void cutTreePits(Mesh &, std::span<const StreetProp>, const glm::mat4 &toStreet);
// Returns the diffuser batch, whose emission follows solar elevation.
std::size_t appendStreetFixtures(std::vector<Draw> &, std::span<const StreetProp>);
}
