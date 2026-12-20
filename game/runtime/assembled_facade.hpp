#pragma once
#include "engine/renderer/material.hpp"
#include "engine/settlement/city_style.hpp"

namespace omg::settlement::walkable {
struct Parcel;
// Shared by the resident shop payload and the street shell at its address.
// Glass, opening controls, room lighting and exit markings remain resident-owned.
struct AssembledFacade {
    city::CityStyle design;
    city::Lettering cafe, store, entry, office;
    Material panel;
};
AssembledFacade assembly(const Parcel &,city::Id place);
}
