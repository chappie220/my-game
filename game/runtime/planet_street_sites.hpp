#pragma once
#include "game/runtime/street_views.hpp"
#include <array>
#include <optional>
#include <string_view>

namespace omg::settlement::walkable {
inline bool portalSite(std::string_view name) {
    return name=="city_interchange_link" || name=="city_portal_aerial" || name=="city_portal_ground" || name=="city_portal_walk";
}
inline bool planetHomeSite(std::string_view name) {
    constexpr std::string_view sites[]{"living_room","bedroom","kitchen_dining",
        "shop_interior","study_or_office","interior_closeup","door_transition",
        "factory_entry","factory_interior","courtyard_entry","courtyard_interior",
        "civic_interior","steep_or_compact_entry","compact_interior","tower_lobby_or_upper"};
    for (auto site:sites)
        if (name==site) return true;
    return false;
}
// Fixed local camera poses in the actual landed district. These never move the walker.
inline std::optional<StreetShot> planetStreetSite(std::string_view name) {
    struct Station { std::string_view name; StreetShot shot; };
    constexpr Station stations[]{
        {"planet_city_regression", {{-35.,-2.,2.2}, {-12.,8.,4.8}, 1.06f}},
        {"street_frontage", {{-35.,-2.,2.2}, {-12.,8.,4.8}, 1.06f}},
        {"junction_furniture", {{2.1,-1.4,2.15}, {-7.,-5.5,1.45}, .99f}},
        {"city_overview_check", {{-66.,-73.,64.}, {12.,5.,6.}, .90f}},
        {"city_overview", {{-66.,-73.,64.}, {12.,5.,6.}, .90f}},
        {"facade_closeup", {{-18.,-.65,1.55}, {-25.,-9.,1.94}, .94f}},
        {"slope_street", {{19.,-2.6,1.15}, {9.,-7.,1.38}, .90f}}
    };
    for (auto &station : stations)
        if (station.name==name) return station.shot;
    return std::nullopt;
}
}
