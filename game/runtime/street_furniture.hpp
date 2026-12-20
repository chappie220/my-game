#pragma once

#include "engine/renderer/frame.hpp"
#include "game/settlement/walkable_props.hpp"
#include <cstddef>
#include <span>

namespace omg::city { struct Graph; struct Pavement; }
namespace omg::settlement::walkable {
class PlanetRoam;
inline constexpr double lensReach=armReach+.377, lensHeight=lampHeight-.316;
std::vector<StreetProp> surveyedStreetProps(const Plan &,std::uint64_t seed,
        const PlanetRoam &,const city::Graph &,const city::Pavement &);
std::vector<StreetProp> planetStreetProps(const Plan &,std::uint64_t seed,
        const PlanetRoam &,const city::Graph &,const city::Pavement &);
std::optional<std::size_t> appendPlanetFixtures(std::vector<Draw> &, std::span<const StreetProp>);
void openKerb(Mesh &, glm::dvec2 start, glm::dvec2 out, double halfWidth);
// Cut only the upper paving slabs. The caller finalizes the resulting mesh.
void cutTreePits(Mesh &, std::span<const StreetProp>, const glm::mat4 &toStreet);
glm::vec3 diffuserEmission(float demand);
// Returns the diffuser batch for weather and twilight control.
std::size_t appendStreetFixtures(std::vector<Draw> &, std::span<const StreetProp>);
}
