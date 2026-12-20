#pragma once
#include "game/highrise/scene.hpp"
#include "engine/settlement/city_style.hpp"

namespace omg::highrise {
Scene planetOffice(int floors,std::uint64_t seed,const std::filesystem::path &assets,
                   const std::filesystem::path &weights,const city::CityStyle &front);
void officeFacade(Scene &,int level,const city::CityStyle &front);
} // namespace omg::highrise
