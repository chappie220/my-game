#include "engine/environment/world.hpp"
#include "engine/planet/coordinates.hpp"
#include <fstream>
#include <iomanip>
namespace omg::env {
void World::report(const std::filesystem::path &p) const {
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(p);
    out.imbue(std::locale::classic());
    out << "id,tile,hour,latitude,longitude,elevation_m,ocean,air_K,surface_K,soil_K,pressure_Pa,rh,"
           "specific,vapor_Pa,wind_east,wind_north,cloud,sun_Wm2,daylight_h,precip_mm,evap_mm,snow_mm,"
           "water_mm,soil_mm,capacity_mm,groundwater_mm,infiltration_mm,runoff_mm,basin,receiver,catchment_"
           "m2,flow_m3s,erosion_kgm2,soil,zone,biome,plant,suitability,cover,co2_ppm,oxygen,indoor_K,"
           "indoor_rh,closed,spill_m,weathered_kgm2,deposited_kgm2,mean_K,rain_mm_day,nutrients,"
           "permeability,stage,seed\n"
        << std::setprecision(17);
    std::vector<const Room *> rooms(grid_.size());
    for (auto &b : buildings_)
        rooms[b.region] = &b.rooms[0];
    for (unsigned i = 0; i < grid_.size(); ++i) {
        auto &c = grid_[i];
        auto &b = communities_[i];
        auto a = glm::degrees(planet::angles(c.up));
        auto wind = planet::Tangent::at(c.up).local(c.up + c.wind);
        out << i << ',' << c.tile.key() << ',' << hour_ << ',' << a.x << ',' << a.y << ',' << c.height
            << ',' << c.ocean << ',' << c.air << ',' << c.surface << ',' << c.soilK << ',' << c.pressure
            << ',' << c.rh << ',' << c.specific << ',' << c.vaporPressure << ',' << wind.x << ',' << wind.y
            << ',' << c.cloud << ',' << c.irradiance << ',' << c.daylight << ',' << c.precip << ','
            << c.evap << ',' << c.snow << ',' << c.water << ',' << c.moisture << ',' << c.capacity << ','
            << c.groundwater << ',' << c.infiltration << ',' << c.runoff << ',' << c.basin << ','
            << c.receiver << ',' << c.catchment << ',' << c.flow << ',' << c.erosion << ',' << int(c.soil)
            << ',' << int(b.zone) << ','
            << (c.ocean  ? "ocean"
                : b.days ? biomes[b.dominant]
                         : "pending")
            << ',' << (c.ocean ? "none" : species[b.best].name) << ',' << b.plants[b.best].suitability
            << ',' << c.vegetation << ',';
        if (auto r = rooms[i])
            out << r->co2Ppm() << ',' << r->oxygen() << ',' << r->kelvin << ',' << r->humidity();
        else
            out << ",,,";
        out << ',' << c.closed << ',' << c.spill << ',' << c.weathered << ',' << c.deposited << ','
            << b.mean << ',' << b.rain << ',' << c.nutrients << ',' << c.permeability << ','
            << int(b.plants[b.best].stage) << ',' << def_.seed << '\n';
    }
    out.close();
}
} // namespace omg::env
